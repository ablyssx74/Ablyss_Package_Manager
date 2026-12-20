// The Haiku window of the Ablyss Package Manager, made with Haiku's own kits; Vitruvian, which has the same kits, uses
// it too. Everything that is not a window is in
// ../core.
//
//     Ablyss_Package_Manager              the window
//     Ablyss_Package_Manager --list       what the window would show, as text
#include "manager.h"
#include "net.h"

#include <Alert.h>
#include <Application.h>
#include <Button.h>
#include <Entry.h>
#include <Font.h>
#include <LayoutBuilder.h>
#include <ListItem.h>
#include <ListView.h>
#include <Messenger.h>
#include <OS.h>
#include <Path.h>
#include <Roster.h>
#include <ScrollView.h>
#include <StatusBar.h>
#include <String.h>
#include <StringView.h>
#include <TextView.h>
#include <Window.h>

#include <image.h>

#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

extern char** environ;

using namespace ablyss_package_manager;

namespace {

const char* const kSignature = "application/x-vnd.ablyss-packagemanager";

// The programs that can be restarted from here once they have been installed
const char* const kDockSignature = "application/x-vnd.hdesktop";
#ifdef __VOS__
const char* const kSystemFolder = "/system";
const char* const kDockFile = "/system/apps/hdesktop";
const char* const kRemoveByHand = "sudo apt remove ";
const char* const kInstallByHand = "sudo apt install";
// (the stateless system adds apps with vos-bundle)
static const char* RemoveByHand() { return ablyss_package_manager::StatelessSystem() ? "sudo vos-bundle remove " : kRemoveByHand; }
static const char* InstallByHand() { return ablyss_package_manager::StatelessSystem() ? "sudo vos-bundle install" : kInstallByHand; }
#else
const char* const kSystemFolder = "/boot/system";
const char* const kDockFile = "/boot/system/apps/hdesktop";
const char* const kRemoveByHand = "pkgman uninstall ";
const char* const kInstallByHand = "pkgman install";
static const char* RemoveByHand() { return kRemoveByHand; }
static const char* InstallByHand() { return kInstallByHand; }
#endif
const char* const kSnakeSignature = "application/x-vnd.snaketracker-server";
// (what SnakeTracker's server is told, as its own update window tells it: snaketracker_server.cpp)
const uint32 kSnakeHandled = 'SnUH';	// an installation is looked after: it is not to ask about the changed package itself
const uint32 kSnakeRestart = 'SnUA';	// the answer to its question, which restarts Tracker, the Deskbar and the server

enum {
	kSelected = 'selc',
	kRefresh = 'rfsh',
	kInstall = 'inst',
	kPage = 'page',
	kCatalog = 'ctlg',		// the worker: the list of apps is here
	kStatus = 'stat',		// ... what there is for one of them
	kLooked = 'lkdd',		// ... that was all
	kProgress = 'prog',		// ... of a download
	kInstalling = 'isng',	// ... the download is good, the installer runs
	kDone = 'done',			// ... an installation ended
	kOpen = 'open',
	kRemove = 'rmve',
	kPlan = 'plan'			// what removing would take away
};

// what the worker hands over with a message (the window that takes the message out owns it)
struct News {
	std::vector<App> apps;
	std::string warning;
	Status status;
};

std::string DataCatalog()
{
	const std::string installed = std::string(kSystemFolder) + "/data/ablyss_package_manager/catalog.json";
	if (access(installed.c_str(), R_OK) == 0)
		return installed;
	app_info info;
	BPath path;
	if (be_app != nullptr && be_app->GetAppInfo(&info) == B_OK && BEntry(&info.ref).GetPath(&path) == B_OK
		&& path.GetParent(&path) == B_OK)
		return std::string(path.Path()) + "/catalog.json";
	return "catalog.json";
}

const char* StateText(const Status& status)
{
	switch (status.state) {
		case State::kNotInstalled: return "Not installed";
		case State::kUpdate: return "Update available";
		case State::kCurrent: return "Up to date";
		case State::kNewer: return "Newer than released";
		case State::kNoDownload: return status.installed.empty() ? "No download yet" : "Installed";
		default: return status.error.empty() ? "Looking" B_UTF8_ELLIPSIS : "Unknown";
	}
}

// Runs the installer and waits for it; what it said comes back. Its input is only what is given here, so that a question
// it should ask beyond that ends it instead of leaving it waiting.
// It is started with load_image(), which makes no copy of this program first: with posix_spawn() the copy of a program
// that has several threads could hang on a lock before it ever became the installer, and the window waited for ever.
bool RunCommand(const std::vector<std::string>& command, std::string& output, const char* input = nullptr)
{
	int ends[2];
	if (command.empty() || pipe(ends) != 0)
		return false;
	fcntl(ends[0], F_SETFD, FD_CLOEXEC);
	std::vector<const char*> arguments;
	for (const std::string& argument : command)
		arguments.push_back(argument.c_str());
	arguments.push_back(nullptr);

	// the new program gets this one's first three files: they are changed for as long as it takes to start it
	int kept[3];
	for (int i = 0; i < 3; i++) {
		kept[i] = dup(i);
		if (kept[i] >= 0)
			fcntl(kept[i], F_SETFD, FD_CLOEXEC);
	}
	int nothing = -1;
	if (input != nullptr) {
		int given[2];
		if (pipe(given) == 0) {
			(void)!write(given[1], input, strlen(input));		// (a few bytes: the pipe holds them)
			close(given[1]);
			nothing = given[0];
		}
	}
	if (nothing < 0)
		nothing = open("/dev/null", O_RDONLY);
	dup2(nothing, 0);
	dup2(ends[1], 1);
	dup2(ends[1], 2);
	if (nothing > 2)
		close(nothing);
	if (ends[1] > 2)
		close(ends[1]);
	const thread_id child = load_image(arguments.size() - 1, arguments.data(), const_cast<const char**>(environ));
	for (int i = 0; i < 3; i++) {
		if (kept[i] >= 0) {
			dup2(kept[i], i);
			close(kept[i]);
		} else
			close(i);
	}
	if (child < 0 || resume_thread(child) != B_OK) {
		close(ends[0]);
		output = strerror(child < 0 ? child : B_ERROR);
		return false;
	}
	char buffer[4096];
	ssize_t got;
	while ((got = read(ends[0], buffer, sizeof(buffer))) > 0) {
		output.append(buffer, got);
		if (output.size() > 65536)
			output.erase(0, output.size() - 32768);
	}
	close(ends[0]);
	int result = 0;
	return waitpid(child, &result, 0) == child && WIFEXITED(result) && WEXITSTATUS(result) == 0;
}

// Whether the downloaded files may be installed. On Vitruvian apt is asked first what it would do: an app must not bring a
// new V\OS with it, and takes no other package away unless that is agreed to. If not, text says why.
bool MayInstall(const Platform& platform, const std::string& name, const std::vector<std::string>& files, std::string& text)
{
	if (platform.target != "vitruvian")
		return true;
	std::string output;
	if (!RunCommand(SimulateCommand(files), output))
		return true;		// (apt cannot do it: the installation fails the same way, and says why)
	const InstallPlan plan = ReadInstallPlan(output);
	if (!plan.systemTo.empty()) {
		text = name + " needs a newer V\\OS (you have " + plan.systemFrom + "). Nothing was installed.\n"
			"Installing it would also update V\\OS to " + plan.systemTo + ". Update your system first, then install it again.";
		return false;
	}
	if (plan.removed.empty())
		return true;
	std::string question = "Installing " + name + " will remove these packages:";
	for (const std::string& package : plan.removed)
		question += "\n    " + package;
	BAlert* alert = new BAlert("install", question.c_str(), "Cancel", "Install and remove them", nullptr, B_WIDTH_AS_USUAL,
		B_WARNING_ALERT);
	alert->SetShortcut(0, B_ESCAPE);
	if (alert->Go() == 1)
		return true;
	text = "Nothing was installed.";
	return false;
}

class AppItem : public BListItem {
public:
	explicit AppItem(const char* name) : fName(name), fState("Looking" B_UTF8_ELLIPSIS) {}

	void Set(const Status& status)
	{
		fState = StateText(status);
		fUpdate = status.state == State::kUpdate;
	}

	void DrawItem(BView* view, BRect frame, bool) override
	{
		view->SetLowColor(ui_color(IsSelected() ? B_LIST_SELECTED_BACKGROUND_COLOR : B_LIST_BACKGROUND_COLOR));
		view->FillRect(frame, B_SOLID_LOW);
		view->SetHighColor(ui_color(IsSelected() ? B_LIST_SELECTED_ITEM_TEXT_COLOR : B_LIST_ITEM_TEXT_COLOR));
		BFont font(be_plain_font);
		if (fUpdate)
			font = *be_bold_font;
		view->SetFont(&font);
		font_height height;
		font.GetHeight(&height);
		const float base = floorf(frame.top + (frame.Height() - height.ascent - height.descent) / 2 + height.ascent) + 1;
		const float stateWidth = font.StringWidth(fState.String());
		BString name(fName);
		font.TruncateString(&name, B_TRUNCATE_END, frame.Width() - stateWidth - 24);
		view->DrawString(name.String(), BPoint(frame.left + 6, base));
		view->DrawString(fState.String(), BPoint(frame.right - stateWidth - 6, base));
	}

	void Update(BView* owner, const BFont* font) override
	{
		BListItem::Update(owner, font);
		SetHeight(ceilf(font->Size() * 1.8f));
	}

private:
	BString fName, fState;
	bool fUpdate = false;
};

// (each row's state is drawn against the right edge: when the width changes all of the list is drawn again, or the old
// text stays where it was)
class AppList : public BListView {
public:
	explicit AppList(const char* name) : BListView(name) {}

	void FrameResized(float width, float height) override
	{
		BListView::FrameResized(width, height);
		Invalidate();
	}
};

// (the text is wrapped to the width the view really has)
class WrappedText : public BTextView {
public:
	explicit WrappedText(const char* name) : BTextView(name) {}

	void FrameResized(float width, float height) override
	{
		BTextView::FrameResized(width, height);
		SetTextRect(Bounds());
	}
};

// a text that wraps and cannot be edited
BTextView* Text(const char* name, bool panel)
{
	BTextView* view = new WrappedText(name);
	view->MakeEditable(false);
	view->SetWordWrap(true);
	if (panel) {
		view->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
		view->SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
		rgb_color color = ui_color(B_PANEL_TEXT_COLOR);
		view->SetFontAndColor(be_plain_font, B_FONT_ALL, &color);
		view->MakeSelectable(false);
	}
	return view;
}

void SetLines(BTextView* view, float lines)
{
	font_height height;
	be_plain_font->GetHeight(&height);
	const float size = ceilf((height.ascent + height.descent + height.leading) * lines) + 6;
	view->SetExplicitMinSize(BSize(100, size));
	view->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, size));
}

void Put(BTextView* view, const std::string& text)
{
	if (text != view->Text()) {
		view->SetText(text.c_str());
		view->SetTextRect(view->Bounds());
		view->ScrollToOffset(0);
	}
}

BStringView* Line(const char* name)
{
	BStringView* view = new BStringView(name, "");
	view->SetTruncation(B_TRUNCATE_END);
	view->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	return view;
}

class MainWindow : public BWindow {
public:
	MainWindow()
		: BWindow(BRect(0, 0, 80 * be_plain_font->Size(), 50 * be_plain_font->Size()), "Ablyss Package Manager",
			B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS | B_QUIT_ON_WINDOW_CLOSE)
	{
		fList = new AppList("apps");
		fList->SetSelectionMessage(new BMessage(kSelected));
		BScrollView* listScroll = new BScrollView("apps scroll", fList, 0, false, true);
		listScroll->SetExplicitMinSize(BSize(26 * be_plain_font->Size(), B_SIZE_UNSET));

		fTitle = Line("title");
		BFont big(be_bold_font);
		big.SetSize(big.Size() * 1.5f);
		fTitle->SetFont(&big);
		fTagline = Line("tagline");
		fAbout = Text("about", true);
		SetLines(fAbout, 4.5f);
		fInstalled = Line("installed");
		fReleased = Line("released");
		fAlso = Line("also");
		fNotesTitle = Line("notes title");
		fNotesTitle->SetFont(be_bold_font);
		fNotesTitle->SetText("Release notes");
		fNotes = Text("notes", false);
		fNotes->SetInsets(6, 4, 6, 4);
		BScrollView* notesScroll = new BScrollView("notes scroll", fNotes, 0, false, true);
		fProblem = Text("problem", true);
		SetLines(fProblem, 3);
		fProgress = new BStatusBar("progress");
		fProgress->SetMaxValue(100);
		fRefresh = new BButton("Check again", new BMessage(kRefresh));
		fPage = new BButton("Release page", new BMessage(kPage));
		fAction = new BButton("Install", new BMessage(kInstall));
		fOpen = new BButton("Open", new BMessage(kOpen));
		fRemove = new BButton("Uninstall", new BMessage(kRemove));
		fSummary = Line("summary");

		BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_DEFAULT_SPACING)
			.SetInsets(B_USE_WINDOW_SPACING)
			.AddSplit(B_HORIZONTAL)
				.Add(listScroll, 2)
				.AddGroup(B_VERTICAL, B_USE_HALF_ITEM_SPACING, 3)
					.Add(fTitle)
					.Add(fTagline)
					.Add(fAbout)
					.Add(fInstalled)
					.Add(fReleased)
					.Add(fAlso)
					.AddStrut(B_USE_HALF_ITEM_SPACING)
					.Add(fNotesTitle)
					.Add(notesScroll, 10)
					.Add(fProblem)
					.Add(fProgress)
					.AddGroup(B_HORIZONTAL)
						.Add(fRefresh)
						.AddGlue()
						.Add(fPage)
						.Add(fRemove)
						.Add(fOpen)
						.Add(fAction)
					.End()
				.End()
			.End()
			.Add(fSummary);

		fProgress->Hide();
		CenterOnScreen();
		Show_();
		Look(false);
	}

	bool QuitRequested() override
	{
		if (fInstalling) {
			// an installation is not cut off half way
			(new BAlert("busy", "An installation is running. The window can be closed when it has finished.", "OK"))->Go(nullptr);
			return false;
		}
		Hide();
		Stop();
		return true;
	}

	void MessageReceived(BMessage* message) override
	{
		News* raw = nullptr;
		std::unique_ptr<News> news(message->FindPointer("news", reinterpret_cast<void**>(&raw)) == B_OK ? raw : nullptr);
		const int32 round = message->GetInt32("round", -1);
		if (round >= 0 && round != fRound)
			return;		// (from a look that was given up)
		switch (message->what) {
			case kSelected:
				Show_();
				break;
			case kRefresh:
				Look(true);
				break;
			case kInstall:
				Install();
				break;
			case kOpen:
				Open();
				break;
			case kRemove:
				AskRemove();
				break;
			case kPlan:
				Remove(message);
				break;
			case kPage: {
				const int32 i = Selected();
				if (i >= 0 && fStatus[i].offer.page.compare(0, 8, "https://") == 0) {
					char* url = const_cast<char*>(fStatus[i].offer.page.c_str());
					be_roster->Launch("application/x-vnd.Be.URL.https", 1, &url);
				}
				break;
			}
			case kCatalog:
				if (news) {
					if (!news->apps.empty())
						Fill(news->apps);
					fWarning = news->warning;
				}
				break;
			case kStatus: {
				const int32 i = message->GetInt32("index", -1);
				if (news && i >= 0 && i < static_cast<int32>(fStatus.size())) {
					fStatus[i] = news->status;
					static_cast<AppItem*>(fList->ItemAt(i))->Set(news->status);
					fList->InvalidateItem(i);
					if (i == Selected())
						Show_();
				}
				break;
			}
			case kLooked:
				fBusy = false;
				Summarize();
				Show_();
				break;
			case kProgress: {
				const int32 part = message->GetInt32("part", 0);
				fProgress->Update(part - fProgress->CurrentValue());
				break;
			}
			case kInstalling:
				Put(fProblem, "The download is correct (SHA-256). Installing" B_UTF8_ELLIPSIS);
				break;
			case kDone:
				fInstalling = false;
				fBusy = false;
				fProgress->Hide();
				fFailedApp = message->GetString("app", "");
				fFailedText = message->GetString("text", "");
				if (Fix(message))
					break;
				if (!message->GetBool("installed", false) || !OfferRestart(fFailedApp))
					Look(false);
				break;
			default:
				BWindow::MessageReceived(message);
		}
	}

private:
	// (the worker never waits for the window for long: the window may be waiting for the worker)
	static void Send(const BMessenger& to, BMessage& message, News* news = nullptr)
	{
		if (news != nullptr)
			message.AddPointer("news", news);
		if (to.SendMessage(&message, static_cast<BHandler*>(nullptr), 2000000) != B_OK)
			delete news;
	}

	void Stop()
	{
		fStop = true;
		if (fWorker.joinable())
			fWorker.join();
		fStop = false;
	}

	void Look(bool fresh)
	{
		if (fBusy)
			return;
		Stop();
		fBusy = true;
		fSummary->SetText("Looking for apps and updates" B_UTF8_ELLIPSIS);
		Show_();
		const int32 round = ++fRound;
		const BMessenger to(this);
		const Platform platform = fPlatform;
		const std::string installed = DataCatalog();
		fWorker = std::thread([this, fresh, round, to, platform, installed]() {
			News* list = new News;
			std::string error;
			const bool ok = LoadCatalog(platform, installed, list->apps, list->warning, error);
			if (!ok)
				list->warning = error;
			const std::vector<App> apps = ok ? list->apps : std::vector<App>();
			BMessage catalog(kCatalog);
			catalog.AddInt32("round", round);
			Send(to, catalog, list);
			for (size_t i = 0; i < apps.size() && !fStop; i++) {
				News* one = new News;
				one->status = Check(apps[i], platform, fresh);
				BMessage message(kStatus);
				message.AddInt32("round", round);
				message.AddInt32("index", static_cast<int32>(i));
				Send(to, message, one);
			}
			BMessage looked(kLooked);
			looked.AddInt32("round", round);
			Send(to, looked);
		});
	}

	void Fill(const std::vector<App>& apps)
	{
		const int32 before = Selected();
		const std::string chosen = before >= 0 ? fApps[before].id : std::string();
		while (BListItem* item = fList->RemoveItem(static_cast<int32>(0)))
			delete item;
		fApps = apps;
		fStatus.assign(apps.size(), Status());
		int32 select = 0;
		for (size_t i = 0; i < apps.size(); i++) {
			fList->AddItem(new AppItem(apps[i].name.c_str()));
			if (apps[i].id == chosen)
				select = static_cast<int32>(i);
		}
		fList->Select(select);
		fList->ScrollToSelection();
		Show_();
	}

	void Summarize()
	{
		int updates = 0, installed = 0;
		for (const Status& status : fStatus) {
			updates += status.state == State::kUpdate;
			installed += !status.installed.empty();
		}
		BString text;
		text.SetToFormat("%d apps for %s, %d installed, %d with an update.", static_cast<int>(fApps.size()),
			fPlatform.title.c_str(), installed, updates);
		if (!fWarning.empty())
			text << "  " << fWarning.c_str();
		fSummary->SetText(text.String());
		fSummary->SetToolTip(text.String());
	}

	int32 Selected() const
	{
		const int32 i = fList->CurrentSelection();
		return i >= 0 && i < static_cast<int32>(fApps.size()) ? i : -1;
	}

	// brings the right half up to date with the app that is chosen
	void Show_()
	{
		const int32 i = Selected();
		const bool have = i >= 0;
		const Status status = have ? fStatus[i] : Status();
		const Offer& offer = status.offer;
		fTitle->SetText(have ? fApps[i].name.c_str() : "");
		fTagline->SetText(have ? fApps[i].description.c_str() : "");
		Put(fAbout, have ? fApps[i].about : "");
		BString installed, released;
		if (have)
			installed << "Installed: " << (status.installed.empty() ? "no" : status.installed.c_str());
		if (!offer.version.empty())
			released.SetToFormat("Released: %s  (%.1f MiB)", offer.version.c_str(), offer.size / 1048576.0);
		else if (status.state == State::kNoDownload)
			released = "Released: no package for this system yet";
		fInstalled->SetText(installed.String());
		fReleased->SetText(released.String());
		BString also;
		std::vector<Needed> needed;
		std::string missing;
		if (have && !fBusy && (status.state == State::kNotInstalled || status.state == State::kUpdate)) {
			if (Needs(fApps, fStatus, i, needed, missing)) {
				for (const Needed& one : needed) {
					BString part;
					part.SetToFormat("%s %s %s (%.1f MiB)", also.IsEmpty() ? "Also installs:" : ",", one.name.c_str(),
						one.offer.version.c_str(), one.offer.size / 1048576.0);
					also << part;
				}
			} else
				also = missing.c_str();
		}
		fAlso->SetText(also.String());
		fAlso->SetToolTip(also.IsEmpty() ? nullptr : also.String());
		fNotesTitle->SetText(status.state == State::kUpdate ? "What changed since your version" : "Release notes");
		Put(fNotes, offer.notes);
		if (!fInstalling)
			Put(fProblem, have && fFailedApp == fApps[i].id ? fFailedText : status.error);
		fAction->SetLabel(status.state == State::kUpdate ? "Update" : "Install");
		fAction->SetEnabled(have && !fBusy
			&& (status.state == State::kNotInstalled || status.state == State::kUpdate));
		fPage->SetEnabled(!offer.page.empty());
		fRefresh->SetEnabled(!fBusy);
		const bool present = have && !status.installed.empty();
		fRemove->SetEnabled(present && !fBusy);
		fOpen->SetEnabled(present && !fInstalling && CanOpen(fApps[i]));
	}

	// (the program itself is not offered: it is open)
	bool CanOpen(const App& app) const
	{
		return !app.noOpen && app.id != "ablyss_package_manager" && !LaunchTarget(fPlatform, app.package).empty();
	}

	void Open()
	{
		const int32 i = Selected();
		if (i < 0)
			return;
		const std::string program = LaunchTarget(fPlatform, fApps[i].package);
		entry_ref ref;
		status_t result = program.empty() ? B_ENTRY_NOT_FOUND : get_ref_for_path(program.c_str(), &ref);
		if (result == B_OK)
			result = be_roster->Launch(&ref);
		if (result != B_OK && result != B_ALREADY_RUNNING)
			Put(fProblem, fApps[i].name + " could not be opened: " + strerror(result));
	}

	// when old copies are what stopped an installation: says so, and on "Fix" moves them away and installs again.
	// false: nothing was started.
	bool Fix(BMessage* done)
	{
		std::vector<std::string> files;
		const char* file = nullptr;
		for (int32 n = 0; done->FindString("leftover", n, &file) == B_OK; n++)
			files.push_back(file);
		if (files.empty())
			return false;
		const App* app = nullptr;
		for (const App& one : fApps) {
			if (one.id == done->GetString("app", ""))
				app = &one;
		}
		if (app == nullptr || fOffers.empty())
			return false;
		BString question;
		question.SetToFormat("%s could not be installed.\n\nOld package copies left in the system are in the way: pkgman takes "
			"them for half-finished downloads and fails on them.", app->name.c_str());
		// (a package may lie in more than one folder: it is named once)
		std::vector<std::string> names;
		for (const std::string& path : files) {
			const std::string name = path.substr(path.rfind('/') + 1);
			bool known = false;
			for (const std::string& other : names)
				known = known || other == name;
			if (!known)
				names.push_back(name);
		}
		for (size_t n = 0; n < names.size() && n < 12; n++)
			question << "\n    " << names[n].c_str();
		if (names.size() > 12) {
			BString more;
			more.SetToFormat("\n    and %d more", static_cast<int>(names.size() - 12));
			question << more;
		}
		question << "\n\n\"Fix\" moves them into the folder \"stale-packages\" in your home folder (nothing is deleted) and "
			"installs again.";
		BAlert* alert = new BAlert("fix", question.String(), "Cancel", "Fix", nullptr, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
		alert->SetShortcut(0, B_ESCAPE);
		if (alert->Go() != 1)
			return false;
		size_t moved = 0;
		std::string folder, error;
		if (!SetAside(files, moved, folder, error)) {
			fFailedText = "The fix did not work: " + error;
			return false;
		}
		const App copy = *app;
		const std::vector<Offer> offers = fOffers;
		Start(copy, offers);
		return true;
	}

	// After an installation: asks whether the copy that is running may be restarted now, and does it.
	// true: hDesktop is being restarted, and kDone comes again when that has ended.
	bool OfferRestart(const std::string& id)
	{
		if (id == "snaketracker") {
			const BMessenger server(kSnakeSignature);
			if (!server.IsValid()) {
				fFailedText = "SnakeTracker was installed. Restart the computer to use it.";
				return false;
			}
			if (AskRestart("SnakeTracker was installed.\n\nTracker and the Deskbar (and the SnakeTracker server) still run what "
					"was there before. Restart them now? Open Tracker windows will close.")) {
				BMessage answer(kSnakeRestart);
				answer.AddInt32("which", 1);
				fFailedText = server.SendMessage(&answer, static_cast<BHandler*>(nullptr), 2000000) == B_OK
					? "SnakeTracker was installed. Tracker and the Deskbar are restarting."
					: "SnakeTracker was installed, but its server did not answer. Restart the computer to use the new version.";
			}
			return false;
		}
		if (id != "hdesktop")
			return false;
		const team_id running = be_roster->TeamFor(kDockSignature);
		if (running < 0 || !AskRestart("hDesktop was installed.\n\nThe one that is running is still the old version. Restart "
				"it now?"))
			return false;
		RestartDock(running);
		return true;
	}

	static bool AskRestart(const char* question)
	{
		BAlert* alert = new BAlert("restart", question, "Later", "Restart now");
		alert->SetShortcut(0, B_ESCAPE);
		return alert->Go() == 1;
	}

	// asks hDesktop to quit (it puts the Deskbar back on its way out), waits for it and starts the new one
	void RestartDock(team_id running)
	{
		Stop();
		fBusy = true;
		fInstalling = true;
		fFailedApp.clear();
		Show_();
		Put(fProblem, "Restarting hDesktop" B_UTF8_ELLIPSIS);
		const int32 round = ++fRound;
		const BMessenger to(this);
		fWorker = std::thread([running, round, to]() {
			status_t error = B_OK;
			BMessenger dock(kDockSignature, running, &error);
			if (error == B_OK)
				dock.SendMessage(B_QUIT_REQUESTED);
			team_info info;
			const bigtime_t until = system_time() + 15000000;
			bool gone = false;
			while (!(gone = get_team_info(running, &info) != B_OK) && system_time() < until)
				snooze(200000);
			const char* text = "hDesktop did not quit. Quit it and start it again to use the new version.";
			if (gone) {
				snooze(500000);
				entry_ref ref;
				text = get_ref_for_path(kDockFile, &ref) == B_OK && be_roster->Launch(&ref) == B_OK
					? "hDesktop was installed and restarted."
					: "hDesktop could not be started. Start it from the Applications menu.";
			}
			BMessage done(kDone);
			done.AddInt32("round", round);
			done.AddString("app", "hdesktop");
			done.AddString("text", text);
			Send(to, done);
		});
	}

	// first asks pkgman what removing the app would take with it
	void AskRemove()
	{
		const int32 i = Selected();
		if (i < 0 || fBusy)
			return;
		const App app = fApps[i];
		std::string name;
		bool home = false;
		if (!InstalledAs(fPlatform, app.package, name, home))
			return;
		Stop();
		fBusy = true;
		fInstalling = true;
		fFailedApp.clear();
		Show_();
		Put(fProblem, "Looking at what removing it would take away" B_UTF8_ELLIPSIS);
		const int32 round = ++fRound;
		const BMessenger to(this);
		const Platform platform = fPlatform;
		fWorker = std::thread([app, name, home, round, to, platform]() {
			std::string output;
			RunCommand(RemoveCommand(platform, name, home, true), output, "no\n");
			// pkgman: "    uninstall package name-version"; apt-get -s: "Remv name [version]"; one line for each
			std::string list;
#ifdef __VOS__
			const std::string mark = "Remv ";
#else
			const std::string mark = "uninstall package ";
#endif
			for (size_t at = output.find(mark); at != std::string::npos; at = output.find(mark, at + 1)) {
				const size_t start = at + mark.size();
				const size_t end = output.find_first_of("\r\n", start);
				list += "\n    " + output.substr(start, end == std::string::npos ? std::string::npos : end - start);
			}
			BMessage message(kPlan);
			message.AddInt32("round", round);
			message.AddString("app", app.id.c_str());
			message.AddString("name", name.c_str());
			message.AddBool("home", home);
			message.AddString("list", list.c_str());
			if (output.size() > 600)
				output.erase(0, output.size() - 600);
			message.AddString("output", output.c_str());
			Send(to, message);
		});
	}

	// shows what would go and removes it if that is what is wanted
	void Remove(BMessage* plan)
	{
		const std::string id = plan->GetString("app", "");
		const std::string name = plan->GetString("name", "");
		const std::string list = plan->GetString("list", "");
		const bool home = plan->GetBool("home", false);
		std::string title = name;
		for (const App& app : fApps) {
			if (app.id == id)
				title = app.name;
		}
		bool go = false;
		if (!list.empty()) {
			BString question;
			question.SetToFormat("Uninstall %s?\n\nThese packages will be removed:%s", title.c_str(), list.c_str());
			if (id == "snaketracker")
				question << "\n\nRestart the computer afterwards to be back on the system's own Tracker and Deskbar.";
			BAlert* alert = new BAlert("uninstall", question.String(), "Cancel", "Uninstall", nullptr, B_WIDTH_AS_USUAL,
				B_WARNING_ALERT);
			alert->SetShortcut(0, B_ESCAPE);
			go = alert->Go() == 1;
		}
		if (!go) {
			fInstalling = false;
			fBusy = false;
			if (list.empty()) {
				fFailedApp = id;
				fFailedText = std::string("It could not be worked out what would be removed. To do it by hand:  ") + RemoveByHand()
					+ name + "\n" + plan->GetString("output", "");
			}
			Look(false);
			return;
		}
		Stop();
		Put(fProblem, "Uninstalling" B_UTF8_ELLIPSIS);
		const int32 round = ++fRound;
		const BMessenger to(this);
		const Platform platform = fPlatform;
		fWorker = std::thread([id, name, title, home, round, to, platform]() {
			std::string output, text;
			if (RunCommand(RemoveCommand(platform, name, home, false), output))
				text = title + " was uninstalled.";
			else {
				if (output.size() > 600)
					output.erase(0, output.size() - 600);
				text = std::string("Uninstalling failed. To do it by hand:  ") + RemoveByHand() + name + "\n" + output;
			}
			BMessage done(kDone);
			done.AddInt32("round", round);
			done.AddString("app", id.c_str());
			done.AddString("text", text.c_str());
			Send(to, done);
		});
	}

	void Install()
	{
		const int32 i = Selected();
		if (i < 0 || fBusy)
			return;
		const App app = fApps[i];
		const Offer offer = fStatus[i].offer;
		std::vector<Needed> needed;
		std::string missing;
		if (!Needs(fApps, fStatus, i, needed, missing)) {
			Put(fProblem, missing);
			return;
		}
		BString question;
		question.SetToFormat("Install %s %s for the whole system?", app.name.c_str(), offer.version.c_str());
		for (const Needed& one : needed) {
			BString part;
			part.SetToFormat("\n\nIt needs %s %s (%.1f MiB), which is installed with it.", one.name.c_str(),
				one.offer.version.c_str(), one.offer.size / 1048576.0);
			question << part;
		}
		BAlert* alert = new BAlert("install", question.String(), "Cancel", "Install");
		alert->SetShortcut(0, B_ESCAPE);
		if (alert->Go() != 1)
			return;
		// what it needs comes first, the app itself last
		std::vector<Offer> offers;
		for (const Needed& one : needed)
			offers.push_back(one.offer);
		offers.push_back(offer);
		Start(app, offers);
	}

	// downloads the packages and has them installed
	void Start(const App& app, const std::vector<Offer>& offers)
	{
		const Offer offer = offers.back();
		fOffers = offers;
		Stop();
		fBusy = true;
		fInstalling = true;
		fFailedApp.clear();
		Show_();
		Put(fProblem, "Downloading " + offer.file + B_UTF8_ELLIPSIS);
		fProgress->Reset();
		fProgress->SetMaxValue(100);
		if (fProgress->IsHidden())
			fProgress->Show();
		const int32 round = ++fRound;
		const BMessenger to(this);
		const Platform platform = fPlatform;
		fWorker = std::thread([this, app, offers, round, to, platform]() {
			std::string error, text;
			std::vector<std::string> files, leftovers;
			long long all = 0, before = 0;
			for (const Offer& one : offers)
				all += one.size;
			int shown = -1;
			bool ok = true;
			for (size_t n = 0; ok && n < offers.size(); n++) {
				std::string file;
				ok = FetchPackage(offers[n], [&](long long now, long long) {
					const int part = all > 0 ? static_cast<int>((before + now) * 100 / all) : 0;
					if (part != shown) {
						shown = part;
						BMessage message(kProgress);
						message.AddInt32("round", round);
						message.AddInt32("part", part);
						Send(to, message);
					}
					return !fStop.load();
				}, file, error);
				before += offers[n].size;
				files.push_back(file);
			}
			bool installed = false;
			if (!ok) {
				text = error;
			} else if (!MayInstall(platform, app.name, files, text)) {
				// (text says why not)
			} else {
				BMessage message(kInstalling);
				message.AddInt32("round", round);
				Send(to, message);
				// (the question about restarting is asked here, once it is installed)
				TellSnakeServer(app.id, true);
				std::string output;
				if (RunCommand(InstallCommand(platform, files, false, app.home), output)) {
					installed = true;
					for (const std::string& file : files)
						unlink(file.c_str());
					if (app.reboot)
						text = app.name + " was installed. It starts working after you restart the computer.";
					else
						text = app.name + " was installed. A copy that is running keeps the old version until it is restarted.";
				} else {
					TellSnakeServer(app.id, false);
					// was a download refused because of an old copy lying about?
					if (platform.target == "haiku" && output.find("Failed to download package") != std::string::npos
						&& output.find("Re-using download") != std::string::npos) {
						std::string plan;
						RunCommand(InstallCommand(platform, files, true, app.home), plan, "no\n");
						leftovers = Leftovers(plan);
					}
					if (output.size() > 600)
						output.erase(0, output.size() - 600);
					text = std::string("The installation failed. To do it by hand:  ") + InstallByHand();
					for (const std::string& file : files)
						text += " " + file;
					text += "\n" + output;
					if (!leftovers.empty()) {
						text = "The installation failed because of old package copies left in the system. Press " 
							"Install again to be offered the fix, or move these files out of their folders by hand:";
						for (const std::string& file : leftovers)
							text += "\n" + file;
					}
				}
			}
			BMessage done(kDone);
			for (const std::string& file : leftovers)
				done.AddString("leftover", file.c_str());
			done.AddInt32("round", round);
			done.AddString("app", app.id.c_str());
			done.AddString("text", text.c_str());
			done.AddBool("installed", installed);
			Send(to, done);
		});
	}

	static void TellSnakeServer(const std::string& id, bool handled)
	{
		const BMessenger server(kSnakeSignature);
		if (id != "snaketracker" || !server.IsValid())
			return;
		BMessage message(kSnakeHandled);
		message.AddBool("handled", handled);
		server.SendMessage(&message, static_cast<BHandler*>(nullptr), 500000);
	}

	const Platform fPlatform = CurrentPlatform();
	std::vector<App> fApps;
	std::vector<Status> fStatus;
	std::string fWarning, fFailedApp, fFailedText;
	std::thread fWorker;
	std::vector<Offer> fOffers;		// what the last installation was of
	std::atomic<bool> fStop{false};
	int32 fRound = 0;
	bool fBusy = false, fInstalling = false;

	BListView* fList;
	BStringView* fTitle;
	BStringView* fTagline;
	BStringView* fInstalled;
	BStringView* fReleased;
	BStringView* fAlso;
	BStringView* fNotesTitle;
	BStringView* fSummary;
	BTextView* fAbout;
	BTextView* fNotes;
	BTextView* fProblem;
	BStatusBar* fProgress;
	BButton* fRefresh;
	BButton* fPage;
	BButton* fAction;
	BButton* fOpen;
	BButton* fRemove;
};

class Application : public BApplication {
public:
	Application() : BApplication(kSignature) {}

	void ReadyToRun() override
	{
		(new MainWindow)->Show();
	}
};

int List()
{
	const Platform platform = CurrentPlatform();
	std::vector<App> apps;
	std::string warning, error;
	if (!LoadCatalog(platform, DataCatalog(), apps, warning, error)) {
		fprintf(stderr, "%s\n", error.c_str());
		return 1;
	}
	if (!warning.empty())
		fprintf(stderr, "%s\n", warning.c_str());
	std::vector<Status> statuses;
	for (const App& app : apps) {
		const Status status = Check(app, platform, false);
		printf("%-32s %-20s installed %-18s released %s\n", app.name.c_str(), StateText(status),
			status.installed.empty() ? "-" : status.installed.c_str(),
			status.offer.version.empty() ? "-" : status.offer.version.c_str());
		if (!status.error.empty())
			printf("    %s\n", status.error.c_str());
		statuses.push_back(status);
	}
	for (size_t i = 0; i < apps.size(); i++) {
		std::vector<Needed> needed;
		std::string missing;
		if (!Needs(apps, statuses, i, needed, missing))
			printf("%s\n", missing.c_str());
		for (const Needed& one : needed)
			printf("%s also installs %s %s\n", apps[i].name.c_str(), one.name.c_str(), one.offer.version.c_str());
	}
	return 0;
}

}	// namespace

int main(int argc, char** argv)
{
	NetInit();
	if (argc > 1 && strcmp(argv[1], "--list") == 0)
		return List();
	Application application;
	application.Run();
	return 0;
}
