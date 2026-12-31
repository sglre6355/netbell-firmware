#include "files/file_store.h"

#include <algorithm>
#include <utility>

namespace netbell {
namespace {

// The partition "spare" of partitions.csv, which has 1728 KB
struct Part {
    std::size_t offset, size;
};
constexpr Part kFacePart = {0, kMaxFaceSize};
constexpr Part kSoundPart = {kMaxFaceSize, kMaxSoundSize};
constexpr Part part_of(FileKind kind) { return kind == FileKind::Face ? kFacePart : kSoundPart; }

constexpr std::size_t kSectorSize = Flash::kSectorSize;

constexpr std::string_view kRanLong = "ran long";

std::span<const std::uint8_t> to_bytes(std::string_view text) {
    return {reinterpret_cast<const std::uint8_t *>(text.data()), text.size()};
}

std::size_t whole_sectors(std::size_t size) { return (size + kSectorSize - 1) / kSectorSize * kSectorSize; }

class FlashSource : public Source {
public:
    FlashSource(const Flash &flash, Part part) : flash_(flash), part_(part) {}
    // A stored file claims its size at offset 4. A WAV omits its first eight bytes from that count.
    FlashSource(const Flash &flash, FileKind kind) : FlashSource(flash, part_of(kind)) {
        const std::size_t claimed = read_number(4).value_or(0);
        const std::size_t extra = kind == FileKind::Sound ? 8 : 0;
        part_.size = claimed <= part_.size - extra ? claimed + extra : 0;
    }
    std::size_t size() const override { return part_.size; }
    bool read_failed() const { return read_failed_; }

private:
    bool do_read(std::size_t offset, std::span<std::uint8_t> buffer) const override {
        if (flash_.read(part_.offset + offset, buffer)) return true;
        read_failed_ = true;
        return false;
    }
    const Flash &flash_;
    Part part_;
    mutable bool read_failed_ = false;
};

// Like a file in the flash, but its first sector is still in memory.
class UploadSource : public Source {
public:
    UploadSource(std::string_view start, const Flash &flash, Part part) : start_(to_bytes(start)), rest_(flash, part) {}
    std::size_t size() const override { return rest_.size(); }

private:
    bool do_read(std::size_t offset, std::span<std::uint8_t> buffer) const override {
        const std::size_t in_memory = offset < start_.size() ? std::min(buffer.size(), start_.size() - offset) : 0;
        std::ranges::copy(start_.subspan(std::min(offset, start_.size()), in_memory), buffer.begin());
        return in_memory == buffer.size() || rest_.read(offset + in_memory, buffer.subspan(in_memory));
    }
    const std::span<const std::uint8_t> start_;
    const FlashSource rest_;
};

// The first sector comes last, as in an upload.
bool write_file(Flash &flash, FileKind kind, std::span<const std::uint8_t> file) {
    if (file.empty()) return false;
    const std::size_t offset = part_of(kind).offset;
    const auto start = file.first(std::min(file.size(), kSectorSize));
    const auto rest = file.subspan(start.size());
    return flash.erase(offset, whole_sectors(file.size())) &&
           (rest.empty() || flash.write(offset + kSectorSize, rest)) && flash.write(offset, start);
}

Bytes read_all(const Source &source) {
    Bytes bytes(source.size());
    if (!bytes.empty() && !source.read(0, bytes.span())) return {};
    return bytes;
}

}  // namespace

FileStore::FileStore(Flash &flash, Storage &storage, std::string_view default_face)
    : flash_(flash), storage_(storage), default_face_(default_face) {}

void FileStore::start(bool after_crash) {
    const std::string before = storage_.load(kCrashesKey).value_or("0");
    const bool short_run = after_crash && before != kRanLong;
    const bool face_is_suspect = short_run && before == "1";  // two short runs in a row
    const char *crashes = short_run && !face_is_suspect ? "1" : "0";
    if (before != crashes) storage_.save(kCrashesKey, crashes);

    const FlashSource stored(flash_, FileKind::Face);
    const auto description = face_is_suspect ? std::nullopt : read_face(stored);
    if (description) {
        status_.face = description->name;
    } else {
        const auto fallback = default_face();
        status_.face = fallback->description.name;
        // A failed read says nothing about the validity of the file. Leave it for another try.
        if (face_is_suspect || !stored.read_failed()) {
            face_ = fallback;
            write_file(flash_, FileKind::Face, face_->file.span());
        }
    }
    status_.face_version = 1;
    status_.has_sound = read_sound(FlashSource(flash_, FileKind::Sound)).has_value();
}

void FileStore::has_run_long() { storage_.save(kCrashesKey, std::string(kRanLong)); }

void FileStore::set_listener(Listener listener) {
    const std::lock_guard lock(mutex_);
    listener_ = std::move(listener);
    tell();
}

void FileStore::tell() {
    if (listener_) listener_(status_);
}

std::shared_ptr<const Face> FileStore::face() {
    const std::lock_guard lock(mutex_);
    if (!face_) face_ = load_face();
    if (!face_) return default_face();
    if (status_.face != face_->description.name) {
        status_.face = face_->description.name;
        tell();
    }
    return face_;
}

std::shared_ptr<const Face> FileStore::load_face() const {
    Bytes file = read_all(FlashSource(flash_, FileKind::Face));
    auto description = read_face(MemorySource(file.span()));
    if (!description) return nullptr;
    return std::make_shared<Face>(std::move(file), *std::move(description));
}

std::shared_ptr<const Face> FileStore::default_face() const {
    Bytes file = make_face(default_face_);
    FaceDescription description = read_face(MemorySource(file.span())).value_or(FaceDescription{});
    return std::make_shared<Face>(std::move(file), std::move(description));
}

std::shared_ptr<const SoundFile> FileStore::sound() {
    const std::lock_guard lock(mutex_);
    return status_.has_sound ? load_sound() : nullptr;
}

std::shared_ptr<const SoundFile> FileStore::load_sound() {
    if (auto sound = sound_.lock()) return sound;
    Bytes file = read_all(FlashSource(flash_, FileKind::Sound));
    const auto data = read_sound(MemorySource(file.span()));
    if (!data) return nullptr;
    auto sound = std::make_shared<SoundFile>(std::move(file), *data);
    sound_ = sound;
    return sound;
}

bool FileStore::claim() {
    const std::lock_guard lock(mutex_);
    return !std::exchange(claimed_, true);
}

void FileStore::release() {
    const std::lock_guard lock(mutex_);
    claimed_ = false;
}

// The next one who needs the face loads it from the flash.
void FileStore::set_face(const std::string &name) {
    const std::lock_guard lock(mutex_);
    face_.reset();
    status_.face = name;
    ++status_.face_version;
    tell();
}

void FileStore::set_has_sound(bool has_sound) {
    const std::lock_guard lock(mutex_);
    sound_.reset();  // a player can still have the previous file
    if (std::exchange(status_.has_sound, has_sound) != has_sound) tell();
}

void FileStore::reset_face() {
    const auto face = default_face();
    write_file(flash_, FileKind::Face, face->file.span());
    set_face(face->description.name);
    release();
}

void FileStore::erase(Flash &flash) {
    for (const Part part : {kFacePart, kSoundPart}) flash.erase(part.offset, kSectorSize);
}

std::expected<std::unique_ptr<FileStore::Upload>, const char *> FileStore::start_upload(FileKind kind,
                                                                                        std::size_t size) {
    if (size == 0 || size > part_of(kind).size) return std::unexpected("file");
    if (!claim()) return std::unexpected("busy");
    return std::unique_ptr<Upload>(new Upload(*this, kind, size));
}

FileStore::Upload::Upload(FileStore &store, FileKind kind, std::size_t size)
    : store_(store), kind_(kind), size_(size) {}

FileStore::Upload::~Upload() {
    if (!is_complete_ && old_face_) write_file(store_.flash_, kind_, old_face_->file.span());
    if (!is_complete_ && old_sound_ && !write_file(store_.flash_, kind_, old_sound_->file.span())) {
        store_.set_has_sound(false);
    }
    store_.release();
}

std::expected<bool, const char *> FileStore::Upload::add(std::string_view piece) {
    if (is_over_) return std::unexpected("file");
    const auto refuse = [this](const char *reason) {
        is_over_ = true;
        return std::unexpected(reason);
    };
    const std::size_t start_size = std::min(size_, kSectorSize);
    if (piece.size() > size_ - (start_.size() + (written_ > kSectorSize ? written_ - kSectorSize : 0))) {
        return refuse("file");
    }
    const bool had_start = start_.size() == start_size;
    const std::string_view to_start = piece.substr(0, start_size - start_.size());
    start_ += to_start;
    piece.remove_prefix(to_start.size());
    if (start_.size() < start_size) return false;

    // Small files fit entirely in the first sector buffer. Check even the CRC and
    // layers before erasing anything, so a bad file cannot cost a full face rewrite.
    if (size_ <= kSectorSize) {
        is_over_ = true;
        return finish();
    }
    // The old file stays until it is clear that the new one is of the right kind.
    if (!had_start) {
        if (!(kind_ == FileKind::Face ? may_be_face : may_be_sound)(start_, size_)) return refuse("file");
        if (!start_writing()) return refuse("storage");
    }
    if (!write(piece)) return refuse("storage");
    if (written_ < size_) return false;
    is_over_ = true;
    return finish();
}

bool FileStore::Upload::start_writing() {
    if (kind_ == FileKind::Face) {
        const std::lock_guard lock(store_.mutex_);
        if (!store_.face_) store_.face_ = store_.load_face();
        old_face_ = store_.face_;
        if (!old_face_) return false;
    } else {
        // The speaker can still start playing the old sound while its flash is being replaced.
        const std::lock_guard lock(store_.mutex_);
        if (store_.status_.has_sound) {
            old_sound_ = store_.load_sound();
            if (!old_sound_) return false;  // keep the old file if the backup does not fit
        }
    }
    written_ = erased_ = kSectorSize;
    return store_.flash_.erase(part_of(kind_).offset, kSectorSize);
}

bool FileStore::Upload::write(std::string_view piece) {
    const std::size_t offset = part_of(kind_).offset;
    const std::size_t end = written_ + piece.size();
    if (end > erased_) {
        const std::size_t size = whole_sectors(end - erased_);
        if (!store_.flash_.erase(offset + erased_, size)) return false;
        erased_ += size;
    }
    if (!piece.empty() && !store_.flash_.write(offset + written_, to_bytes(piece))) return false;
    written_ = end;
    return true;
}

std::expected<bool, const char *> FileStore::Upload::finish() {
    const Part part = {part_of(kind_).offset, size_};
    const UploadSource file(start_, store_.flash_, part);
    const auto face = kind_ == FileKind::Face ? read_face(file) : std::nullopt;
    if (!face && !(kind_ == FileKind::Sound && read_sound(file))) return std::unexpected("file");
    if (size_ <= kSectorSize && !start_writing()) return std::unexpected("storage");
    if (!store_.flash_.write(part.offset, to_bytes(start_))) return std::unexpected("storage");
    is_complete_ = true;
    old_face_.reset();
    if (face) {
        store_.set_face(face->name);
    } else {
        store_.set_has_sound(true);
        old_sound_.reset();
    }
    return true;
}

}  // namespace netbell
