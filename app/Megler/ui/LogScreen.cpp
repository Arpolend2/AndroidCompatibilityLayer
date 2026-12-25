// The log: the last lines of what the core reported through megler_config.log
// and the shell's own (shell/ShellLog.h), readable on the phone itself. The
// same lines are in LocalState\megler.log, the run before in megler.prev.log.
// Above them, Save All Logs: every package's logs, Megler's and each app's
// own package's, in one ZIP for a problem report (shell/LogArchive.h), with
// where it went and Share, which sends it from the phone itself; and Send All Logs, the same logs scrubbed and sent to the
// Megler project from a report's form (ui/ReportScreen.h), with where the reports sent stand.
#include "pch.h"

#include "shell/LogArchive.h"
#include "shell/Platform.h"
#include "shell/Report.h"
#include "shell/ReportText.h"
#include "shell/ShellLog.h"
#include "shell/Strings.h"
#include "shell/Text.h"
#include "ui/AppShell.h"
#include "ui/ReportScreen.h"
#include "ui/Theme.h"

#include <winrt/Windows.ApplicationModel.DataTransfer.h>

namespace megler::app::ui {

using i18n::plural;
using i18n::t;
using namespace winrt;
using namespace winrt::Windows::UI::Xaml;
using namespace winrt::Windows::UI::Xaml::Controls;

namespace {

/// Whether Windows has Share here: an Xbox's says it has not (DataTransferManager.IsSupported, of 1803); a phone's 1703,
/// which has Share but not that question, has.
bool shareable() {
    static const bool can = [] {
        try {
            using winrt::Windows::Foundation::Metadata::ApiInformation;
            if (ApiInformation::IsMethodPresent(L"Windows.ApplicationModel.DataTransfer.DataTransferManager", L"IsSupported"))
                return winrt::Windows::ApplicationModel::DataTransfer::DataTransferManager::IsSupported();
            return true;
        } catch (...) {
            return false;
        }
    }();
    return can;
}

class LogScreen final : public Page {
public:
    using Page::Page;

    std::string title() override { return t("tab.log"); }

    UIElement view() override {
        if (view_) return view_;
        const auto& p = palette();
        Grid root;
        root.Background(brush(p.background));
        for (int i = 0; i < 2; ++i) {
            RowDefinition row;
            row.Height(i == 1 ? GridLengthHelper::FromValueAndType(1, GridUnitType::Star) : GridLengthHelper::Auto());
            root.RowDefinitions().Append(row);
        }
        auto top = vstack(8);
        top.Margin(ThicknessHelper::FromLengths(16, 6, 16, 8));
        add(top, text(t("log.files"), font::caption, weightNormal(), p.secondaryLabel));
        auto buttons = flow(8);
        saveButton_ = tonalButton(t("log.saveAll"), glyphs::download, [this] { save(); });
        add(buttons, saveButton_);
        shareButton_ = textButton(t("log.share"), [this] { share(); });
        setVisible(shareButton_, false);
        add(buttons, shareButton_);
        add(top, buttons);
        // Every log to the Megler project, from a report's form (ui/ReportScreen.h): what Save All Logs gathers, scrubbed.
        sendAllButton_ = textButton(reportText::t("log.sendAll"), [this] {
            report::Subject subject;
            subject.kind = report::Kind::all;
            subject.label = reportText::t("all.label");
            shell_.push(makeReportScreen(shell_, subject));
        });
        sendAllButton_.Margin(ThicknessHelper::FromLengths(-12, -8, 0, 0));
        add(top, sendAllButton_);
        queueText_ = text("", font::bodySmall, weightNormal(), p.onSurfaceVariant);
        queueText_.TextWrapping(TextWrapping::Wrap);
        add(top, queueText_);
        // A report that must go again under a new report_id, which Windows Hello signs: only with the user there.
        sendAgainButton_ = textButton(reportText::t("queue.sendAgain"), [this] {
            sendAgainButton_.IsEnabled(false);
            auto said = std::make_shared<std::string>();
            const std::weak_ptr<Page> weak = shared_from_this();
            shell_.runInBackground([said] { report::sendAgain(*said); }, [this, weak, said] {
                if (!weak.lock()) return;
                sendAgainButton_.IsEnabled(true);
                if (!said->empty()) shell_.alert(reportText::t("send.failedTitle"), *said);
            });
        });
        sendAgainButton_.Margin(ThicknessHelper::FromLengths(-12, -8, 0, 0));
        setVisible(sendAgainButton_, false);
        add(top, sendAgainButton_);
        saveText_ = text(t("log.saveAll.detail"), font::bodySmall, weightNormal(),
                         p.onSurfaceVariant);
        saveText_.TextWrapping(TextWrapping::Wrap);
        add(top, saveText_);
        saveBar_ = ProgressBar();
        saveBar_.Minimum(0);
        saveBar_.Maximum(1);
        saveBar_.Foreground(brush(p.primary));
        saveBar_.Background(brush(p.secondaryContainer));
        setVisible(saveBar_, false);
        add(top, saveBar_);
        root.Children().Append(top);

        lines_ = std::make_unique<LineList>(shellLog::ringCapacity);
        Grid::SetRow(lines_->view(), 1);
        root.Children().Append(lines_->view());

        // Following the newest line, or holding still to be read.
        followLabel_ = text("", font::body, weightNormal(), p.accentText);
        followGlyph_ = glyph(glyphs::pause, font::body, p.accentText);
        auto content = hstack(6);
        add(content, followGlyph_);
        add(content, followLabel_);
        followButton_ = button(content, [this] { setFollowing(!lines_->following()); }, ButtonKind::plain, t("log.follow.name"));
        followButton_.Padding(ThicknessHelper::FromLengths(8, 6, 4, 6));
        setFollowing(true);

        view_ = root;
        return view_;
    }

    UIElement toolbarItem() override { return followButton_; }

    void refresh() override {
        std::vector<std::string> fresh;
        cursor_ = shellLog::take(cursor_, fresh);
        lines_->append(fresh);
        showSaving();
        showReports();
    }

private:
    void setFollowing(bool following) {
        lines_->setFollowing(following);
        followLabel_.Text(hs(t(following ? "log.hold" : "log.follow")));
        followGlyph_.Text(hstring(std::wstring(1, following ? glyphs::pause : glyphs::play)));
    }

    void save() {
        if (logArchive::start()) shellLog::write("logs: Save All Logs");
        showSaving();
    }

    /// Where Save All Logs stands: while it runs, its step and a bar; then where the ZIP went, or why there is none.
    void showSaving() {
        const logArchive::State s = logArchive::state();
        saveButton_.IsEnabled(!s.running);
        setVisible(saveBar_, s.running);
        setVisible(shareButton_, !s.running && s.saved && shareable() && logArchive::file());
        if (s.running) {
            saveBar_.Value(s.total ? double(s.done) / double(s.total) : 0);
            setSaveText(s.step + " " + t("common.sizeOf", {{"done", formattedByteCount(s.done)}, {"total", formattedByteCount(s.total)}}), false);
            return;
        }
        if (s.generation == shownGeneration_) return;
        shownGeneration_ = s.generation;
        if (!s.error.empty()) {
            setSaveText(s.error, true);
        } else if (s.saved) {
            // (Where, as the phone's file manager names it: Pictures is the folder's name in the phone's language.)
            const std::string where = s.where == "Pictures\\Megler\\logs" ? t("log.where.pictures") : s.where;
            std::string said = plural("log.saved", s.files, {{"where", where}, {"name", s.name}, {"size", formattedByteCount(s.size)}});
            if (!s.note.empty())
                said += " " + s.note;
            else if (platform::isMobile())
                said += " " + t("log.saved.phone");
            else
                said += " " + t("log.saved.pc");
            setSaveText(said, false);
        }
    }

    /// Send All Logs where reports are on, and where the reports sent from here stand (shell/Report.h), looked at every
    /// two seconds and whenever the queue changes.
    void showReports() {
        const bool on = report::available();
        setVisible(sendAllButton_, on);
        const unsigned generation = report::queueGeneration();
        if (generation == reportsGeneration_ && ++reportTicks_ % 8 != 0) return;
        reportsGeneration_ = generation;
        const std::string said = on ? report::queueText() : std::string();
        if (narrow(std::wstring(queueText_.Text())) != said) queueText_.Text(hs(said));
        setVisible(queueText_, !said.empty());
        setVisible(sendAgainButton_, on && report::needsUser());
    }

    void setSaveText(const std::string& said, bool error) {
        if (narrow(std::wstring(saveText_.Text())) != said) saveText_.Text(hs(said));
        saveText_.Foreground(brush(error ? palette().error : palette().onSurfaceVariant));
    }

    /// The ZIP to Windows's Share, which sends it on from the phone: mail, a messenger, OneDrive.
    void share() {
        using namespace winrt::Windows::ApplicationModel::DataTransfer;
        const auto file = logArchive::file();
        if (!file) return;
        try {
            // (Once a run: the view's DataRequested hands over whichever ZIP was saved last.)
            static bool registered = false;
            if (!registered) {
                DataTransferManager::GetForCurrentView().DataRequested([](DataTransferManager const&, DataRequestedEventArgs const& e) {
                    const auto saved = logArchive::file();
                    auto request = e.Request();
                    if (!saved) {
                        request.FailWithDisplayText(hs(t("log.share.none")));
                        return;
                    }
                    request.Data().Properties().Title(L"Megler's logs");
                    request.Data().Properties().Description(saved.Name());
                    request.Data().SetStorageItems(winrt::single_threaded_vector<winrt::Windows::Storage::IStorageItem>({saved}));
                });
                registered = true;
            }
            DataTransferManager::ShowShareUI();
            shellLog::write("logs: " + narrow(std::wstring(file.Name())) + " handed to Share");
        } catch (hresult_error const& e) {
            shellLog::write("logs: Share could not be opened: " + narrow(e.message()));
            shell_.alert(t("log.share.failed.title"), t("log.share.failed", {{"why", narrow(e.message())}}));
        }
    }

    UIElement view_{nullptr};
    std::unique_ptr<LineList> lines_;
    Button followButton_{nullptr};
    TextBlock followLabel_{nullptr};
    TextBlock followGlyph_{nullptr};
    Button saveButton_{nullptr};
    Button shareButton_{nullptr};
    Button sendAllButton_{nullptr};
    Button sendAgainButton_{nullptr};
    TextBlock queueText_{nullptr};
    unsigned reportsGeneration_ = 0, reportTicks_ = 0;
    TextBlock saveText_{nullptr};
    ProgressBar saveBar_{nullptr};
    unsigned shownGeneration_ = 0;
    uint64_t cursor_ = 0;
};

} // namespace

std::shared_ptr<Page> makeLogScreen(AppShell& shell) { return std::make_shared<LogScreen>(shell); }

} // namespace megler::app::ui
