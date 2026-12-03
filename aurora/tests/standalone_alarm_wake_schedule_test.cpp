#include "../standalone_alarm_wake_schedule.h"
#include <QCoreApplication>
#include <QEventLoop>
#include <cassert>
#include <thread>
#include <vector>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    using Schedule = StandaloneAlarmWakeSchedule;
    assert(Schedule::delaySeconds(31000, 1000) == 30);
    assert(Schedule::delaySeconds(31001, 1000) == 31);
    assert(Schedule::delaySeconds(999, 1000) == 0);
    assert(Schedule::delaySeconds(std::numeric_limits<qint64>::max(), 0) ==
           std::numeric_limits<int>::max());
    std::vector<Schedule::Completion> stops, starts;
    std::vector<qint64> deadlines;
    {
        Schedule schedule([&](const Schedule::Completion &done) { stops.push_back(done); },
            [&](qint64 deadline, const Schedule::Completion &done) {
                deadlines.push_back(deadline);
                starts.push_back(done);
            }, nullptr, 10);
        schedule.setDeadline(30000);
        schedule.setDeadline(20000);
        assert(stops.size() == 1 && starts.empty());
        auto done = stops.back();
        done(true);
        assert(deadlines.back() == 20000);
        schedule.setDeadline(-1);
        done = starts.back();
        done(true);
        assert(stops.size() == 2);
        done = stops.back();
        done(true);
        assert(!schedule.pending() && starts.size() == 1);
        schedule.setDeadline(-1);
        assert(stops.size() == 2);
        schedule.setDeadline(50000);
        done = stops.back();
        done(false);
        assert(schedule.pending() && starts.size() == 1);
        QEventLoop wait;
        QTimer::singleShot(30, &wait, &QEventLoop::quit);
        wait.exec();
        assert(stops.size() == 4);
        done = stops.back();
        done(true);
        done = starts.back();
        done(false);
        schedule.setDeadline(60000);
        assert(stops.size() == 5);
        done = stops.back();
        done(true);
        done = starts.back();
        done(true);
        assert(!schedule.pending() && deadlines.back() == 60000);
        schedule.setDeadline(60000);
        assert(stops.size() == 5);
        schedule.setDeadline(-1);
        schedule.setDeadline(70000);
        done = stops.back();
        done(true);
        assert(deadlines.back() == 70000);
    }
    starts.back()(true);
    int armed = 0;
    Schedule asynchronous([](const Schedule::Completion &done) {
        QTimer::singleShot(10, QCoreApplication::instance(), [done] { done(true); });
    }, [&](qint64 deadline, const Schedule::Completion &done) {
        assert(deadline == 30000);
        QTimer::singleShot(10, QCoreApplication::instance(), [done, &armed] {
            ++armed;
            done(true);
        });
    });
    std::thread sender([&] { asynchronous.postDeadline(30000); });
    sender.join();
    assert(asynchronous.settleBeforeQuit() && armed == 1);
    assert(asynchronous.settleBeforeQuit() && armed == 2);

    const auto guiThread = std::this_thread::get_id();
    Schedule::Completion stopped;
    int foreignStarts = 0;
    Schedule foreign([&](const Schedule::Completion &done) {
        assert(std::this_thread::get_id() == guiThread && !stopped);
        stopped = done;
    }, [&](qint64 deadline, const Schedule::Completion &done) {
        assert(std::this_thread::get_id() == guiThread && deadline == 15000);
        ++foreignStarts;
        done(true);
    });
    std::thread updates([&] {
        foreign.postDeadline(30000);
        foreign.postDeadline(20000);
        foreign.postDeadline(-1);
        foreign.postDeadline(15000);
    });
    updates.join();
    assert(!stopped && foreignStarts == 0);
    QCoreApplication::processEvents();
    assert(stopped && foreignStarts == 0);
    stopped(true);
    assert(foreignStarts == 1 && !foreign.pending());

    auto *discarded = new Schedule([](const Schedule::Completion &) { assert(false); },
        [](qint64, const Schedule::Completion &) { assert(false); });
    std::thread obsolete([&] { discarded->postDeadline(30000); });
    obsolete.join();
    delete discarded;
    QCoreApplication::processEvents();
    return 0;
}
