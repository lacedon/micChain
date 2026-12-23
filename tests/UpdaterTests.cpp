// Issue #6: when to check, what to offer and what a click does. Background work runs inline; only the dialogs and the swap are faked.
#include "FakeRelease.h"
#include "update/Updater.h"
using namespace micchain::update;
using namespace fakerelease;
using State = Updater::State;

namespace
{
constexpr juce::int64 hour = 3600 * 1000;

struct Fix
{
    TempDir t;
    bool autoOn = true;
    juce::String current = "0.1.0", installError;
    juce::StringArray infos, labels;
    std::function<void()> restart;
    juce::Array<juce::File> revealed, installed;
    juce::File target;
    std::unique_ptr<Updater> updater;

    Fix() { target = makeApp(t / "Apps", "0.1.0"); }

    void offer(const juce::String& version) // writes feed/latest.json like GitHub's "latest release"
    {
        const auto r = publish(t / "feed", makeApp(t / ("build-" + version), version), version);
        auto asset = [](const juce::String& n, const juce::String& u) { return "{\"name\":\"" + n + "\",\"browser_download_url\":\"" + u + "\"}"; };
        (t / "feed/latest.json").replaceWithText("{\"tag_name\":\"v" + version + "\",\"assets\":[" + asset(r.zipName, r.zipUrl) + ","
                                                 + asset("SHA256SUMS.txt", r.sumsUrl) + "]}");
    }

    Updater& make(std::function<void(std::function<void()>)> runner = [](std::function<void()> job) { job(); })
    {
        Updater::Config c;
        c.currentVersion = current;
        c.arch = hostArch();
        c.bundleId = "com.lacedon.micchain.app";
        c.feedUrl = juce::URL(t / "feed/latest.json").toString(false);
        c.allowLocalFeed = true;
        c.appBundle = target;
        c.workDir = t / "work";
        c.downloadsDir = t / "Downloads";
        Updater::Hooks h;
        h.runInBackground = std::move(runner);
        h.postToMain = [](std::function<void()> f) { f(); };
        h.autoCheckEnabled = [this] { return autoOn; };
        h.confirmRestart = [this](const juce::String&, std::function<void()> yes) { restart = std::move(yes); };
        h.showInfo = [this](const juce::String& s) { infos.add(s); };
        h.reveal = [this](const juce::File& f) { revealed.add(f); };
        h.installAndQuit = [this](const juce::File& app) { installed.add(app); return installError; };
        updater = std::make_unique<Updater>(c, std::move(h));
        updater->onChanged = [this] { labels.addIfNotAlreadyThere(updater->menuLabel()); };
        return *updater;
    }
};
}

TEST_CASE("updater: an automatic check offers a newer release quietly", "[update]")
{
    Fix f;
    f.offer("0.2.0");
    auto& u = f.make();
    CHECK(u.menuLabel().isEmpty());
    u.tick(hour);
    CHECK(u.state() == State::available);
    CHECK(u.menuLabel() == "Update to v0.2.0");
    CHECK(u.canStart());
    CHECK(f.infos.isEmpty());
}

TEST_CASE("updater: automatic checks run at launch and then once a day", "[update]")
{
    Fix f;
    f.offer("0.1.0");
    auto& u = f.make();
    u.tick(hour); // launch: up to date
    f.offer("0.2.0");
    u.tick(24 * hour);
    CHECK(u.state() == State::idle);
    u.tick(25 * hour);
    CHECK(u.state() == State::available);
}

TEST_CASE("updater: a failed automatic check is silent and is retried after an hour", "[update]")
{
    Fix f;
    auto& u = f.make();
    u.tick(hour); // no feed yet
    CHECK(f.infos.isEmpty());
    f.offer("0.2.0");
    u.tick(hour + hour / 2);
    CHECK(u.state() == State::idle);
    u.tick(2 * hour);
    CHECK(u.state() == State::available);
}

TEST_CASE("updater: no automatic check when switched off or for a local build; a manual check still works", "[update]")
{
    for (bool local : { false, true })
    {
        Fix f;
        if (local) f.current = "0.1.0-5-gabc-dirty";
        else f.autoOn = false;
        f.offer("0.2.0");
        auto& u = f.make();
        u.tick(hour);
        CHECK(u.state() == State::idle);
        u.check(true);
        CHECK(u.state() == State::available);
        CHECK(f.infos.size() == 1);
        CHECK(f.infos[0].contains("v0.2.0"));
    }
}

TEST_CASE("updater: a manual check reports up to date and errors", "[update]")
{
    Fix f;
    auto& u = f.make();
    u.check(true);
    CHECK(f.infos[0].containsIgnoreCase("failed"));
    f.offer("0.1.0");
    u.check(true);
    CHECK(f.infos[1].containsIgnoreCase("up to date"));
    CHECK(u.state() == State::idle);
}

TEST_CASE("updater: starting downloads, asks to restart, and only installs on yes", "[update]")
{
    Fix f;
    f.offer("0.2.0");
    auto& u = f.make();
    u.check(false);
    u.start();
    CHECK(u.state() == State::ready);
    CHECK(f.labels.joinIntoString("|").contains("Downloading update... 100%"));
    CHECK(u.menuLabel() == "Update to v0.2.0");
    REQUIRE(f.restart != nullptr);
    CHECK(f.installed.isEmpty()); // "Later": nothing happens, the item stays
    f.restart = nullptr;
    u.start(); // asks again without downloading again
    REQUIRE(f.restart != nullptr);
    f.restart();
    REQUIRE(f.installed.size() == 1);
    CHECK(verifyApp(f.installed[0], "com.lacedon.micchain.app", "0.2.0", hostArch()).isEmpty());
}

TEST_CASE("updater: an installer that does not start is reported", "[update]")
{
    Fix f;
    f.offer("0.2.0");
    f.installError = "no installer";
    auto& u = f.make();
    u.check(false);
    u.start();
    f.restart();
    CHECK(f.infos.joinIntoString(" ").contains("no installer"));
    CHECK(u.state() == State::ready);
}

TEST_CASE("updater: a staged app that has gone is downloaded again", "[update]")
{
    Fix f;
    f.offer("0.2.0");
    auto& u = f.make();
    u.check(false);
    u.start();
    (f.t / "work").deleteRecursively();
    f.restart();
    CHECK(f.installed.isEmpty());
    CHECK(u.state() == State::available);
}

TEST_CASE("updater: a bad download is reported and can be retried", "[update]")
{
    Fix f;
    f.offer("0.2.0");
    (f.t / "feed/SHA256SUMS.txt").replaceWithText("junk");
    auto& u = f.make();
    u.check(false);
    u.start();
    CHECK(f.infos.joinIntoString(" ").containsIgnoreCase("checksum"));
    CHECK(u.state() == State::available);
    CHECK(f.restart == nullptr);
}

TEST_CASE("updater: if the app cannot be replaced, the zip goes to Downloads and is shown", "[update]")
{
    Fix f;
    f.offer("0.2.0");
    f.target = f.t / "nowhere/MicChain.app";
    auto& u = f.make();
    u.check(false);
    u.start();
    REQUIRE(f.revealed.size() == 1);
    CHECK(f.revealed[0].getParentDirectory() == f.t / "Downloads");
    CHECK(f.revealed[0].existsAsFile());
    CHECK(f.infos.size() == 1);
    CHECK(f.restart == nullptr);
    CHECK(u.state() == State::available);
}

TEST_CASE("updater: a check that finishes after the download has started does not undo it", "[update]")
{
    Fix f;
    f.offer("0.2.0");
    std::vector<std::function<void()>> jobs;
    bool hold = false;
    auto& u = f.make([&](std::function<void()> job) { if (hold) jobs.push_back(std::move(job)); else job(); });
    u.check(false);
    hold = true;
    u.check(false); // still running...
    hold = false;
    u.start();      // ...when the user clicks
    REQUIRE(u.state() == State::ready);
    f.offer("0.3.0");
    for (auto& job : jobs) job();
    CHECK(u.state() == State::ready);
    CHECK(u.menuLabel() == "Update to v0.2.0");
}
