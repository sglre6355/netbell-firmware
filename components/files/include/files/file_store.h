#pragma once

#include <expected>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>

#include "core/core.h"
#include "core/ports.h"
#include "files/face_file.h"
#include "files/sound_file.h"

namespace netbell {

// Capacities of the two parts of the spare partition, in bytes.
inline constexpr std::size_t kMaxFaceSize = 1280 * 1024;
inline constexpr std::size_t kMaxSoundSize = 448 * 1024;

// The part of the flash that holds the files
class Flash {
public:
    static constexpr std::size_t kSectorSize = 4096;

    virtual ~Flash() = default;
    virtual bool read(std::size_t offset, std::span<std::uint8_t> buffer) const = 0;
    virtual bool erase(std::size_t offset, std::size_t size) = 0;                     // whole sectors
    virtual bool write(std::size_t offset, std::span<const std::uint8_t> bytes) = 0;  // where it is erased
};

// A valid sound in memory
struct SoundFile {
    Bytes file;
    SoundData data;

    std::span<const std::uint8_t> blocks() const { return file.span().subspan(data.offset, data.size); }
};

enum class FileKind { Face, Sound };

// Keeps one face and one sound, docs/clock-faces.md. Any task may use it.
class FileStore {
public:
    class Upload;
    using Listener = std::function<void(const FileStatus &)>;

    // The storage is for the restarts after errors. The description of the default face has to outlive this.
    FileStore(Flash &flash, Storage &storage, std::string_view default_face);

    // Has to come first. Afterwards there is a valid face.
    void start(bool after_crash);
    // To be called once the clock has run for a while. Then a crash has nothing to do with those before.
    void has_run_long();

    // Hears of the status now and after every change.
    void set_listener(Listener listener);

    // Never empty. It stays in memory while anyone uses it.
    std::shared_ptr<const Face> face();
    std::shared_ptr<const SoundFile> sound();  // empty if there is none

    // There is one upload at a time. The reason for a refusal is "busy" or "file".
    std::expected<std::unique_ptr<Upload>, const char *> start_upload(FileKind kind, std::size_t size);

    // Bringing back the default face takes a while, so it has two steps. Only if the first one, which returns
    // at once, is successful, the second one has to follow.
    bool claim_reset() { return claim(); }
    void reset_face();

    // Removes both files. The next start brings the default face.
    static void erase(Flash &flash);

private:
    static constexpr const char *kCrashesKey = "face_crashes";

    bool claim();
    void release();
    std::shared_ptr<const Face> load_face() const;
    std::shared_ptr<const SoundFile> load_sound();  // with mutex_ held
    std::shared_ptr<const Face> default_face() const;
    void set_face(const std::string &name);
    void set_has_sound(bool has_sound);
    void tell();

    Flash &flash_;
    Storage &storage_;
    const std::string_view default_face_;

    std::mutex mutex_;  // for the rest
    bool claimed_ = false;
    FileStatus status_;
    Listener listener_;
    std::shared_ptr<const Face> face_;  // empty until someone needs it
    std::weak_ptr<const SoundFile> sound_;  // shares one copy during playback and replacement
};

// A file that arrives in pieces. An unfinished upload restores the previous file on destruction.
class FileStore::Upload {
public:
    ~Upload();

    // True once the file is complete and in use. The reason for a refusal is "file" or "storage", and nothing
    // can follow it.
    std::expected<bool, const char *> add(std::string_view piece);

private:
    friend class FileStore;
    Upload(FileStore &store, FileKind kind, std::size_t size);

    bool start_writing();
    bool write(std::string_view piece);
    std::expected<bool, const char *> finish();

    FileStore &store_;
    const FileKind kind_;
    const std::size_t size_;
    std::string start_;        // The first sector. It is written last, so that an incomplete file is not valid.
    std::size_t written_ = 0;  // the end of what was written so far
    std::size_t erased_ = 0;
    std::shared_ptr<const Face> old_face_;  // once writing has started
    std::shared_ptr<const SoundFile> old_sound_;
    bool is_over_ = false;                  // complete or refused
    bool is_complete_ = false;
};

}  // namespace netbell
