// Compares the conversions of the core with those of the C library.

#include <doctest/doctest.h>

#include <cstdlib>

#include "core/date.h"
#include "core/time_zone.h"

namespace netbell {

TEST_SUITE_BEGIN("time");

TEST_CASE("dates") {
    CHECK(days_since_1970({1970, 1, 1}) == 0);
    CHECK(days_since_1970({2000, 3, 1}) == 11017);
    CHECK(weekday({2026, 12, 28}) == 1);
    for (std::int64_t days = 0; days < 80000; ++days) {
        const Date date = date_from_days(days);
        if (days_since_1970(date) != days || parse_date(to_string(date)) != date) FAIL(to_string(date));
    }
    for (const char *text : {"", "2026-02-29", "2026-13-01", "2026-00-01", "2026-01-32", "2026-1-01", "26-01-01",
                             "2026/01/01", "2026-01-01 ", "-026-01-01", "2026-01--1"}) {
        CAPTURE(std::string(text));
        CHECK_FALSE(parse_date(text));
    }
    CHECK(parse_date("2028-02-29") == Date{2028, 2, 29});
}

TEST_CASE("local times agree with those of the C library") {
    for (const char *text : {
             "JST-9", "UTC0", "EST5EDT,M3.2.0,M11.1.0", "EST5EDT", "CET-1CEST,M3.5.0,M10.5.0/3",
             "GMT0BST,M3.5.0/1,M10.5.0", "IST-1GMT0,M10.5.0,M3.5.0/1",  // Ireland has its standard time in summer
             "AEST-10AEDT,M10.1.0,M4.1.0/3", "<+1030>-10:30<+11>-11,M10.1.0,M4.1.0", "NST3:30NDT,M3.2.0,M11.1.0",
             "<-02>2<-01>,M3.5.0/-1,M10.5.0/0", "IST-2IDT,M3.4.4/26,M10.5.0", "<+0330>-3:30",
             "ABC3DEF,J60,J300", "ABC3DEF,59,299/4:30:15"}) {
        CAPTURE(std::string(text));
        const auto zone = TimeZone::parse(text);
        REQUIRE(zone);
        setenv("TZ", text, 1);
        tzset();
        for (Seconds utc = 1'700'000'000; utc < 2'200'000'000; utc += 1777 * 60 + 13) {
            const std::time_t time = utc;
            std::tm expected{};
            localtime_r(&time, &expected);
            const std::tm actual = zone->local(utc);
            const auto key = [](const std::tm &tm) {
                return std::tuple(tm.tm_year, tm.tm_mon, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, tm.tm_wday,
                                  tm.tm_yday);
            };
            if (key(actual) != key(expected)) FAIL("differs at " << utc);

            // The way back leads to the same moment, or to the first of two that show the same time.
            const Date date{actual.tm_year + 1900, actual.tm_mon + 1, actual.tm_mday};
            const Seconds back = zone->utc(date, actual.tm_hour, actual.tm_min) + actual.tm_sec;
            const std::tm again = zone->local(back);
            if (key(again) != key(actual) || back > utc) FAIL("does not lead back at " << utc);
        }
    }
}

TEST_CASE("skipped and repeated local times") {
    const TimeZone zone = *TimeZone::parse("CET-1CEST,M3.5.0,M10.5.0/3");
    // On 28 March 2027 the clocks go from 2:00 to 3:00, so 2:30 counts as 3:30.
    CHECK(zone.local(zone.utc({2027, 3, 28}, 2, 30)).tm_hour == 3);
    CHECK(zone.local(zone.utc({2027, 3, 28}, 2, 30)).tm_min == 30);
    CHECK(zone.utc({2027, 3, 28}, 3, 0) - zone.utc({2027, 3, 28}, 1, 59) == 60);
    // On 31 October 2027 they go back from 3:00 to 2:00, so 2:30 comes twice.
    const Seconds first = zone.utc({2027, 10, 31}, 2, 30);
    CHECK(zone.local(first).tm_isdst == 1);
    CHECK(zone.local(first + 3600).tm_min == 30);
    CHECK(zone.local(first + 3600).tm_hour == 2);
}

TEST_CASE("texts that are not in POSIX format") {
    for (const char *text : {"", "JST", "J-9", "JST-25", "JST-9:60", "JST-9x", "<JST-9", "<+9>-9", "JST-9JDT,",
                             "JST-9JDT,M3.2.0", "JST-9JDT,M3.2.0,M11.6.0", "JST-9JDT,M3.2.0,M11.1.7",
                             "JST-9JDT,M3.2.0,M11.1.0,", "JST-9JDT,J0,J1", "JST-9JDT,366,1", "JST-9JDT,M3.2.0/168,J1"}) {
        CAPTURE(std::string(text));
        CHECK_FALSE(TimeZone::parse(text));
    }
}

TEST_SUITE_END();

}  // namespace netbell
