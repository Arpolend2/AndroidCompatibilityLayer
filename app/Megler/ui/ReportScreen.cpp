#include "pch.h"

#include "ui/ReportScreen.h"

#include "shell/Files.h"
#include "shell/Platform.h"
#include "shell/ReportText.h"
#include "shell/ShellLog.h"
#include "shell/Strings.h"
#include "ui/Theme.h"

namespace megler::app::ui {

using namespace winrt;
using namespace winrt::Windows::UI::Xaml;
using namespace winrt::Windows::UI::Xaml::Controls;
using reportText::t;

namespace {

/// A row of a list of choices, as Material's (and Settings' own): a radio button at its start, filled in the primary
/// colour when it is the one chosen, its title and a line under it.
Grid choiceRow(const std::string& title, const std::string& detail, bool chosen) {
    const auto& p = palette();
    Grid row;
    ColumnDefinition c0, c1;
    c0.Width(GridLengthHelper::Auto());
    c1.Width(GridLengthHelper::FromValueAndType(1, GridUnitType::Star));
    row.ColumnDefinitions().Append(c0);
    row.ColumnDefinitions().Append(c1);
    Grid radio;
    radio.Width(20);
    radio.Height(20);
    radio.VerticalAlignment(VerticalAlignment::Center);
    radio.Margin(ThicknessHelper::FromLengths(2, 0, 18, 0));
    winrt::Windows::UI::Xaml::Shapes::Ellipse ring;
    ring.Stroke(brush(chosen ? p.primary : p.onSurfaceVariant));
    ring.StrokeThickness(2);
    radio.Children().Append(ring);
    if (chosen) {
        winrt::Windows::UI::Xaml::Shapes::Ellipse dot;
        dot.Width(10);
        dot.Height(10);
        dot.Fill(brush(p.primary));
        radio.Children().Append(dot);
    }
    row.Children().Append(radio);
    auto titles = vstack(0);
    titles.VerticalAlignment(VerticalAlignment::Center);
    add(titles, text(title, font::bodyLarge, weightNormal(), p.onSurface));
    auto second = text(detail, font::bodyMedium, weightNormal(), p.onSurfaceVariant);
    second.TextWrapping(TextWrapping::Wrap);
    add(titles, second);
    Grid::SetColumn(titles, 1);
    row.Children().Append(titles);
    row.MinHeight(56);
    row.Padding(ThicknessHelper::FromLengths(16, 8, 24, 8));
    return row;
}

TextBlock wrapped(const std::string& s, double size, Color color) {
    auto block = text(s, size, weightNormal(), color);
    block.TextWrapping(TextWrapping::Wrap);
    return block;
}

std::string joined(const std::vector<std::string>& items, const char* separator) {
    std::string out;
    for (const auto& item : items) out += (out.empty() ? "" : separator) + item;
    return out;
}

/// The lines of the public header, of report.json and of each scrubbed log, as the preview shows them. Off the UI thread.
std::vector<std::string> previewLines(const report::Draft& draft, const reports::Json& header, const reports::Json& report) {
    std::vector<std::string> out;
    const auto addLines = [&out](const std::string& text) {
        size_t at = 0;
        while (at < text.size()) {
            size_t end = text.find('\n', at);
            if (end == std::string::npos) end = text.size();
            std::string line = text.substr(at, end - at);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            out.push_back(line);
            at = end + 1;
        }
    };
    out.push_back("# " + t("view.header"));
    addLines(header.pretty());
    out.push_back("");
    out.push_back("# " + t("view.report"));
    addLines(report.pretty());
    out.push_back("");
    out.push_back("# " + t("view.log"));
    for (const reports::ScrubbedFile& f : draft.files) {
        out.push_back("");
        out.push_back(t("view.file", {{"name", f.name}, {"size", formattedByteCount(f.size)}}));
        std::string text;
        if (files::read(f.path, text)) addLines(text);
    }
    return out;
}

class ReportPreviewScreen final : public Page {
public:
    ReportPreviewScreen(AppShell& shell, std::shared_ptr<report::Preparation> prepared, std::string status, std::string comment)
        : Page(shell), prepared_(std::move(prepared)), status_(std::move(status)), comment_(std::move(comment)) {}

    std::string title() override { return t("view.title"); }

    UIElement view() override {
        if (view_) return view_;
        lines_ = std::make_unique<LineList>(1u << 20);
        lines_->setFollowing(false);
        lines_->append({t("log.preparing")});
        view_ = lines_->view();
        // Made and read off the UI thread (every log is read and hashed), shown at once.
        auto lines = std::make_shared<std::vector<std::string>>();
        auto prepared = prepared_;
        const std::string status = status_, comment = comment_;
        const std::weak_ptr<Page> weak = shared_from_this();
        shell_.runInBackground([lines, prepared, status, comment] {
                                   const reports::Json full = report::reportOf(prepared->draft(), status, comment);
                                   *lines = previewLines(prepared->draft(), report::headerPreview(prepared->draft(), full), full);
                               },
                               [this, weak, lines] {
                                   if (!weak.lock()) return;
                                   lines_->clear();
                                   lines_->append(*lines);
                               });
        return view_;
    }

private:
    std::shared_ptr<report::Preparation> prepared_;
    std::string status_, comment_;
    UIElement view_{nullptr};
    std::unique_ptr<LineList> lines_;
};

class ReportScreen final : public Page {
public:
    ReportScreen(AppShell& shell, report::Subject subject) : Page(shell), subject_(std::move(subject)) {
        if (!subject_.crash.empty()) status_ = "broken";
        // All logs: no status is asked (one for every app in them would say nothing); the protocol's "none".
        if (subject_.kind != report::Kind::app) status_ = "none";
        prepared_ = report::prepare(subject_);
    }

    std::string title() override { return t("form.title"); }

    UIElement view() override {
        if (view_) return view_;
        const auto& p = palette();
        auto column = vstack(0);
        column.Padding(ThicknessHelper::FromLengths(16, 8, 16, 24));
        const bool app = subject_.kind == report::Kind::app;
        add(column, wrapped(app ? t("form.intro.app", {{"app", subject_.label}}) : t("form.intro.all"), font::bodyMedium, p.onSurfaceVariant));
        if (!subject_.crash.empty()) {
            auto crash = wrapped(t("form.crash", {{"app", subject_.label}}), font::bodyMedium, p.onSurface);
            crash.Margin(ThicknessHelper::FromLengths(0, 8, 0, 0));
            add(column, crash);
        }
        if (report::testKey() && report::configured()) {
            auto warning = card(wrapped(t("form.testKey"), font::bodyMedium, p.orange), 12, 12);
            warning.Margin(ThicknessHelper::FromLengths(0, 12, 0, 0));
            add(column, warning);
        }

        factsHost_ = ContentControl();
        factsHost_.HorizontalContentAlignment(HorizontalAlignment::Stretch);
        factsHost_.Content(listSection(t("facts.title"), {listItem(t("log.preparing"), "")}));
        add(column, factsHost_);

        if (app) {
            statusHost_ = ContentControl();
            statusHost_.HorizontalContentAlignment(HorizontalAlignment::Stretch);
            add(column, statusHost_);
            showStatus();
        }

        auto commentHeader = sectionHeader(t("comment.title"));
        add(column, commentHeader);
        auto field = textField(comment_, "", t("comment.placeholder"));
        comment_.AcceptsReturn(true);
        comment_.TextWrapping(TextWrapping::Wrap);
        comment_.MaxLength(int32_t(reports::v1::commentMaxChars));
        comment_.MinHeight(96);
        comment_.VerticalAlignment(VerticalAlignment::Stretch);
        comment_.Padding(ThicknessHelper::FromLengths(16, 12, 16, 12));
        // Caveats and Partly Works say what does not work: the table shows it in the cell (megler-reports README).
        comment_.TextChanged([this](auto&&, auto&&) { updateSend(); });
        field.MinHeight(96);
        add(column, field);
        auto commentNote = wrapped(t("comment.footer"), font::bodySmall, p.onSurfaceVariant);
        commentNote.Margin(ThicknessHelper::FromLengths(0, 6, 0, 0));
        add(column, commentNote);

        add(column, sectionHeader(t("log.title")));
        logText_ = wrapped(t("log.preparing"), font::bodyMedium, p.onSurface);
        add(column, logText_);
        logBar_ = ProgressBar();
        logBar_.IsIndeterminate(true);
        logBar_.Foreground(brush(p.primary));
        logBar_.Background(brush(p.secondaryContainer));
        logBar_.Margin(ThicknessHelper::FromLengths(0, 8, 0, 0));
        add(column, logBar_);
        auto logNote = wrapped(t("log.footer"), font::bodySmall, p.onSurfaceVariant);
        logNote.Margin(ThicknessHelper::FromLengths(0, 6, 0, 0));
        add(column, logNote);
        viewButton_ = outlinedButton(t("view.button"), glyphs::search, [this] { preview(); });
        viewButton_.HorizontalAlignment(HorizontalAlignment::Left);
        viewButton_.Margin(ThicknessHelper::FromLengths(0, 12, 0, 0));
        viewButton_.IsEnabled(false);
        add(column, viewButton_);

        sendButton_ = primaryButton(t("send.button"), glyphs::send, [this] { sendIt(); });
        sendButton_.HorizontalAlignment(HorizontalAlignment::Left);
        sendButton_.Margin(ThicknessHelper::FromLengths(0, 24, 0, 0));
        add(column, sendButton_);
        sendNote_ = wrapped("", font::bodySmall, p.onSurfaceVariant);
        sendNote_.Margin(ThicknessHelper::FromLengths(0, 8, 0, 0));
        add(column, sendNote_);
        updateSend();

        view_ = scrollingPage(column);
        return view_;
    }

    void refresh() override {
        if (!prepared_) return;
        if (!prepared_->done()) {
            const std::string step = prepared_->step();
            if (!step.empty() && step != shownStep_) {
                shownStep_ = step;
                logText_.Text(hs(step));
            }
            return;
        }
        if (!shownDraft_) {
            shownDraft_ = true;
            showDraft();
        }
    }

private:
    void showStatus() {
        static const char* const statuses[] = {"works", "caveats", "partial", "broken"};
        std::vector<UIElement> rows;
        for (const char* s : statuses) {
            const std::string status = s;
            rows.push_back(button(choiceRow(t("status." + status), t("status." + status + ".detail"), status_ == status), [this, status] {
                status_ = status;
                showStatus();
                updateSend();
            }, ButtonKind::plain, t("status." + status)));
        }
        statusHost_.Content(listSection(t("status.title"), rows));
    }

    void showDraft() {
        const auto& p = palette();
        setVisible(logBar_, false);
        const std::string error = prepared_->error();
        const report::Draft& d = prepared_->draft();
        // The facts, as report.json has them.
        std::vector<UIElement> rows;
        const reports::Facts& f = d.facts;
        const std::string tier = reports::tierFor(f);
        rows.push_back(labeledContent(t("facts.device"), (f.manufacturer.empty() ? "" : f.manufacturer + " ") + f.model));
        rows.push_back(listItem(t("facts.class") + ": " + tier, reports::tierDescription(tier)));
        rows.push_back(labeledContent(t("facts.windows"), reports::osName(f) + " " + f.osVersion + " (" + f.osArch + ")"));
        rows.push_back(labeledContent(t("facts.megler"), f.meglerVersion + " (" + f.meglerArch + ")"));
        // An app's log is of its last run, which may have been on an older Megler: the report says that version (the worker
        // holds the log to it), and the table counts it there. Said here, with how to send one of this Megler's.
        if (subject_.kind == report::Kind::app && !f.meglerVersion.empty() && f.meglerVersion != platform::packageVersion()) {
            auto older = wrapped(t("log.olderMegler", {{"old", f.meglerVersion}, {"now", platform::packageVersion()}, {"app", subject_.label}}),
                                 font::bodySmall, p.onSurfaceVariant);
            older.Margin(ThicknessHelper::FromLengths(16, 0, 24, 8));
            rows.push_back(older);
        }
        if (subject_.kind == report::Kind::app) {
            rows.push_back(labeledContent(t("facts.app"), subject_.label + " (" + subject_.package + ")"));
            std::string version = subject_.versionName.empty() ? std::string("—") : subject_.versionName;
            if (subject_.versionCode) version += format(" (%lld)", (long long)subject_.versionCode);
            rows.push_back(labeledContent(t("facts.version"), version));
        } else if (!d.packages.empty()) {
            rows.push_back(listItem(t("facts.apps"), joined(d.packages, ", ")));
        }
        rows.push_back(labeledContent(t("facts.graphics"), d.graphics.empty() ? t("facts.none") : d.graphics));
        rows.push_back(listItem(t("facts.flags"), d.flags.empty() ? t("facts.none") : joined(d.flags, ", ")));
        auto key = vstack(4);
        add(key, listItem(t("facts.key"), reports::deviceKey::describeForUser(d.key)));
        if (d.key.kind != "hello-attested" && !reports::deviceKey::helloChosen()) {
            auto use = textButton(t("key.useHello"), [this] { useHello(); });
            use.Margin(ThicknessHelper::FromLengths(4, -8, 0, 0));
            add(key, use);
            auto note = wrapped(t("key.helloNote"), font::bodySmall, p.onSurfaceVariant);
            note.Margin(ThicknessHelper::FromLengths(16, 0, 24, 8));
            add(key, note);
        }
        rows.push_back(key);
        factsHost_.Content(listSection(t("facts.title"), rows, t("facts.footer")));

        if (!error.empty()) {
            logText_.Text(hs(error));
            logText_.Foreground(brush(p.error));
        } else {
            std::vector<std::string> names;
            for (const reports::ScrubbedFile& file : d.files) names.push_back(file.name + " " + formattedByteCount(file.size));
            std::string said = t("log.ready", {{"files", joined(names, ", ")},
                                               {"removed", std::to_string(d.removed())},
                                               {"size", formattedByteCount(d.fitted.blobBytes)},
                                               {"parts", std::to_string(d.fitted.parts)}});
            bool trimmed = d.fitted.trimmed;
            for (const reports::ScrubbedFile& file : d.files) trimmed = trimmed || file.trimmed;
            if (trimmed) said += " " + t("log.trimmed");
            logText_.Text(hs(said));
            viewButton_.IsEnabled(true);
        }
        updateSend();
    }

    /// Send's state, and the line under it that says why it cannot be pressed.
    void updateSend() {
        if (!sendButton_) return;
        std::string why;
        if (!report::enabled()) why = t("send.off");
        else if (!report::configured()) why = t("send.notSetUp") + ". " + t("send.notSetUp.detail");
        else if (!prepared_ || !prepared_->done()) why = t("log.preparing");
        else if (!prepared_->error().empty()) why = t("log.footer");
        else if (status_.empty()) why = t("send.chooseStatus");
        else if ((status_ == "caveats" || status_ == "partial") && comment().find_first_not_of(" \t\r\n") == std::string::npos) why = t("send.sayWhat");
        if (sending_) why = t("send.signing");
        sendButton_.IsEnabled(why.empty() && !sending_);
        sendNote_.Text(hs(why));
        setVisible(sendNote_, !why.empty());
    }

    std::string comment() const { return comment_ ? narrow(std::wstring(comment_.Text())) : std::string(); }

    void preview() {
        if (!prepared_ || !prepared_->done() || !prepared_->error().empty()) return;
        // (Without an answer yet, its status is empty there: Send waits for one.)
        shell_.push(std::make_shared<ReportPreviewScreen>(shell_, prepared_, status_, comment()));
    }

    void useHello() {
        const std::weak_ptr<Page> weak = shared_from_this();
        auto said = std::make_shared<std::string>();
        shell_.runInBackground([said] { reports::deviceKey::makeHello(*said); }, [this, weak, said] {
            if (!weak.lock()) return;
            shell_.alert(t("settings.hello"), *said);
            // The draft's key is the one it was made with: the form made ready again with the new one.
            if (prepared_ && prepared_->done()) {
                prepared_ = report::prepare(subject_);
                shownDraft_ = false;
                setVisible(logBar_, true);
                viewButton_.IsEnabled(false);
                logText_.Foreground(brush(palette().onSurface));
                updateSend();
            }
        });
    }

    void sendIt() {
        if (sending_ || status_.empty()) return;
        sending_ = true;
        updateSend();
        const std::weak_ptr<Page> weak = shared_from_this();
        auto prepared = prepared_;
        const std::string status = status_, text = comment();
        auto result = std::make_shared<std::pair<bool, std::string>>();
        shellLog::write("reports: Send pressed (" + status + ")");
        shell_.runInBackground([prepared, status, text, result] { result->first = report::send(prepared, status, text, result->second); },
                               [this, weak, result] {
                                   if (!weak.lock()) return;
                                   sending_ = false;
                                   if (result->first) {
                                       AppShell& shell = shell_;
                                       shell.alert(t("send.queuedTitle"), t("send.queued"));
                                       shell.pop();
                                       return;
                                   }
                                   updateSend();
                                   shell_.alert(t("send.failedTitle"), result->second);
                               });
    }

    report::Subject subject_;
    std::shared_ptr<report::Preparation> prepared_;
    std::string status_;
    std::string shownStep_;
    bool shownDraft_ = false;
    bool sending_ = false;
    UIElement view_{nullptr};
    ContentControl factsHost_{nullptr};
    ContentControl statusHost_{nullptr};
    TextBox comment_{nullptr};
    TextBlock logText_{nullptr};
    ProgressBar logBar_{nullptr};
    Button viewButton_{nullptr};
    Button sendButton_{nullptr};
    TextBlock sendNote_{nullptr};
};

} // namespace

std::shared_ptr<Page> makeReportScreen(AppShell& shell, report::Subject subject) {
    return std::make_shared<ReportScreen>(shell, std::move(subject));
}

UIElement reportsSettingsSection(AppShell& shell, std::function<void()> rebuild) {
    const auto& p = palette();
    std::vector<UIElement> rows;
    if (!report::deviceCounts()) return listSection(t("settings.title"), {listItem(t("settings.mobileOnly"), "", glyphs::info)});
    const bool on = report::enabled();
    rows.push_back(button(choiceRow(t("settings.on"), t("settings.on.detail"), on), [rebuild] {
        report::setEnabled(true);
        rebuild();
    }, ButtonKind::plain, t("settings.on")));
    rows.push_back(button(choiceRow(t("settings.off"), t("settings.off.detail"), !on), [rebuild] {
        report::setEnabled(false);
        rebuild();
    }, ButtonKind::plain, t("settings.off")));
    if (on) {
        const bool hello = reports::deviceKey::helloChosen();
        AppShell* shellPtr = &shell;
        rows.push_back(button(listItem(t("settings.hello"), hello ? t("settings.helloOn") : t("settings.helloOff"), glyphs::contact),
                              [shellPtr, hello, rebuild] {
                                  if (hello) {
                                      shellPtr->runInBackground([] { reports::deviceKey::dropHello(); }, rebuild);
                                      return;
                                  }
                                  auto said = std::make_shared<std::string>();
                                  shellPtr->runInBackground([said] { reports::deviceKey::makeHello(*said); }, [shellPtr, said, rebuild] {
                                      shellPtr->alert(t("settings.hello"), *said);
                                      rebuild();
                                  });
                              },
                              ButtonKind::plain, t("settings.hello")));
        const std::string queue = report::queueText();
        rows.push_back(listItem(queue.empty() ? t("queue.none") : queue, "", glyphs::send));
        if (report::waiting()) {
            auto actions = flow(0);
            actions.Margin(ThicknessHelper::FromLengths(4, -8, 0, 0));
            if (report::needsUser()) {
                add(actions, textButton(t("queue.sendAgain"), [shellPtr, rebuild] {
                    auto said = std::make_shared<std::string>();
                    shellPtr->runInBackground([said] { report::sendAgain(*said); }, [shellPtr, said, rebuild] {
                        if (!said->empty()) shellPtr->alert(t("send.failedTitle"), *said);
                        rebuild();
                    });
                }));
            }
            add(actions, textButton(t("queue.sendNow"), [rebuild] {
                report::retryAll();
                rebuild();
            }));
            add(actions, textButton(t("queue.delete"), [shellPtr, rebuild] {
                shellPtr->confirm(t("queue.deleteConfirm"), t("queue.deleteDetail"), t("queue.delete"), true, [rebuild] {
                    report::deleteWaiting();
                    rebuild();
                });
            }, p.error));
            rows.push_back(actions);
        }
    }
    return listSection(t("settings.title"), rows, t("settings.footer"));
}

} // namespace megler::app::ui
