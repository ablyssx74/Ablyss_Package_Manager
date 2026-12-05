// The Linux window (Qt 6) of the Ablyss Package Manager. Everything that is not a window is in ../core.
//
//     ablyss_package_manager              the window
//     ablyss_package_manager --list       what the window would show, as text
#include "manager.h"
#include "net.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QSplitter>
#include <QStandardPaths>
#include <QTimer>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <signal.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

#ifndef ABLYSS_PACKAGE_MANAGER_DATA_DIR
#define ABLYSS_PACKAGE_MANAGER_DATA_DIR "/usr/share/ablyss_package_manager"
#endif

using namespace ablyss_package_manager;

static QString Q(const std::string& s) { return QString::fromStdString(s); }

// (a test build may point this elsewhere)
#ifndef ABLYSS_PACKAGE_MANAGER_DOCK
#define ABLYSS_PACKAGE_MANAGER_DOCK "/usr/bin/hdesktop"
#endif
static const char* const kDockFile = ABLYSS_PACKAGE_MANAGER_DOCK;

// the catalog that came with the program: installed, or beside it in a build folder
static std::string InstalledCatalog(const char* program)
{
	const QString installed = ABLYSS_PACKAGE_MANAGER_DATA_DIR "/catalog.json";
	if (QFile::exists(installed))
		return installed.toStdString();
	return (QFileInfo(QString::fromLocal8Bit(program)).absolutePath() + "/catalog.json").toStdString();
}

static QString StateText(const Status& status)
{
	switch (status.state) {
		case State::kNotInstalled: return "Not installed";
		case State::kUpdate: return "Update available";
		case State::kCurrent: return "Up to date";
		case State::kNewer: return "Newer than released";
		case State::kNoDownload: return status.installed.empty() ? "No download yet" : "Installed";
		default: return status.error.empty() ? "Looking…" : "Unknown";
	}
}

class Window : public QWidget {
public:
	explicit Window(const std::string& catalog) : fCatalog(catalog)
	{
		setWindowTitle("Ablyss Package Manager");
		resize(940, 580);

		fList = new QTreeWidget;
		fList->setHeaderLabels({"App", "Status"});
		fList->setRootIsDecorated(false);
		fList->setUniformRowHeights(true);
		fList->header()->setSectionResizeMode(0, QHeaderView::Stretch);
		fList->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
		fList->header()->setStretchLastSection(false);

		fTitle = new QLabel;
		QFont big = fTitle->font();
		big.setPointSizeF(big.pointSizeF() * 1.5);
		big.setBold(true);
		fTitle->setFont(big);
		fAbout = Label();
		fAbout->setStyleSheet("font-style: italic");
		fText = Label();
		fVersions = Label();
		fProblem = Label();
		fNotesTitle = new QLabel("What changed");
		fNotes = new QPlainTextEdit;
		fNotes->setReadOnly(true);
		fNotes->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));

		fProgress = new QProgressBar;
		fProgress->hide();
		fPage = new QPushButton("Release Page");
		fRefresh = new QPushButton("Check Again");
		fAction = new QPushButton("Install");
		fOpen = new QPushButton("Open");
		fRemove = new QPushButton("Uninstall");

		auto* buttons = new QHBoxLayout;
		buttons->addWidget(fRefresh);
		buttons->addStretch();
		buttons->addWidget(fPage);
		buttons->addWidget(fRemove);
		buttons->addWidget(fOpen);
		buttons->addWidget(fAction);

		auto* right = new QWidget;
		auto* detail = new QVBoxLayout(right);
		detail->setContentsMargins(6, 0, 0, 0);
		detail->addWidget(fTitle);
		detail->addWidget(fAbout);
		detail->addWidget(fText);
		detail->addSpacing(8);
		detail->addWidget(fVersions);
		detail->addWidget(fNotesTitle);
		detail->addWidget(fNotes, 1);
		detail->addWidget(fProblem);
		detail->addWidget(fProgress);
		detail->addLayout(buttons);

		auto* split = new QSplitter;
		split->addWidget(fList);
		split->addWidget(right);
		split->setStretchFactor(1, 1);
		split->setSizes({360, 580});
		split->setChildrenCollapsible(false);

		fSummary = Label();
		auto* all = new QVBoxLayout(this);
		all->addWidget(split, 1);
		all->addWidget(fSummary);

		connect(fList, &QTreeWidget::currentItemChanged, this, [this]() { Show(); });
		connect(fRefresh, &QPushButton::clicked, this, [this]() { Load(true); });
		connect(fAction, &QPushButton::clicked, this, [this]() { Install(); });
		connect(fOpen, &QPushButton::clicked, this, [this]() { Open(); });
		connect(fRemove, &QPushButton::clicked, this, [this]() { Remove(); });
		connect(fPage, &QPushButton::clicked, this, [this]() {
			const int i = Selected();
			if (i >= 0 && Q(fStatus[i].offer.page).startsWith("https://"))
				QDesktopServices::openUrl(QUrl(Q(fStatus[i].offer.page)));
		});
		Load(false);
	}

	~Window() override { Stop(); }

protected:
	void closeEvent(QCloseEvent* event) override
	{
		// an installation is not cut off half way
		if (fInstalling || fRestarting)
			event->ignore();
		else
			QWidget::closeEvent(event);
	}

private:
	static QLabel* Label()
	{
		auto* label = new QLabel;
		label->setWordWrap(true);
		label->setTextFormat(Qt::PlainText);
		label->setTextInteractionFlags(Qt::TextSelectableByMouse);
		return label;
	}

	void Stop()
	{
		fStop = true;
		if (fWorker.joinable())
			fWorker.join();
		fStop = false;
	}

	// hands something back to the window's thread
	template <typename F> void Post(F what) { QMetaObject::invokeMethod(this, what, Qt::QueuedConnection); }

	void Busy(bool busy)
	{
		fBusy = busy;
		fRefresh->setEnabled(!busy);
		Show();
	}

	void Load(bool fresh)
	{
		if (fBusy)
			return;
		Stop();
		Busy(true);
		fSummary->setText("Looking for apps and updates…");
		const unsigned round = ++fRound;
		fWorker = std::thread([this, fresh, round]() {
			std::vector<App> apps;
			std::string warning, error;
			const bool ok = LoadCatalog(fPlatform, fCatalog, apps, warning, error);
			Post([this, ok, apps, warning, error, round]() {
				if (round != fRound)
					return;
				if (ok)
					Fill(apps);
				fWarning = Q(ok ? warning : error);
			});
			for (size_t i = 0; ok && i < apps.size() && !fStop; i++) {
				const Status status = Check(apps[i], fPlatform, fresh);
				Post([this, i, status, round]() {
					if (round == fRound)
						Set(i, status);
				});
			}
			Post([this, round]() {
				if (round != fRound)
					return;
				Busy(false);
				Summarize();
			});
		});
	}

	void Fill(const std::vector<App>& apps)
	{
		const int before = Selected();
		const std::string chosen = before >= 0 ? fApps[before].id : std::string();
		fList->clear();
		fApps = apps;
		fStatus.assign(apps.size(), Status());
		for (size_t i = 0; i < apps.size(); i++) {
			auto* item = new QTreeWidgetItem(fList, {Q(apps[i].name), "Looking…"});
			if (apps[i].id == chosen)
				fList->setCurrentItem(item);
		}
		if (fList->currentItem() == nullptr && !apps.empty())
			fList->setCurrentItem(fList->topLevelItem(0));
	}

	void Set(size_t i, const Status& status)
	{
		if (i >= fStatus.size())
			return;
		fStatus[i] = status;
		QTreeWidgetItem* item = fList->topLevelItem(static_cast<int>(i));
		item->setText(1, StateText(status));
		QFont font = item->font(0);
		font.setBold(status.state == State::kUpdate);
		item->setFont(0, font);
		item->setFont(1, font);
		if (static_cast<int>(i) == Selected())
			Show();
	}

	void Summarize()
	{
		int updates = 0, installed = 0;
		for (const Status& status : fStatus) {
			updates += status.state == State::kUpdate;
			installed += !status.installed.empty();
		}
		QString text = QString("%1 apps for %2, %3 installed, %4 with an update.")
			.arg(fApps.size()).arg(Q(fPlatform.title)).arg(installed).arg(updates);
		if (!fWarning.isEmpty())
			text += "  " + fWarning;
		fSummary->setText(text);
	}

	int Selected() const
	{
		const int i = fList->indexOfTopLevelItem(fList->currentItem());
		return i >= 0 && i < static_cast<int>(fApps.size()) ? i : -1;
	}

	void Show()
	{
		const int i = Selected();
		const bool have = i >= 0;
		const Status status = have ? fStatus[i] : Status();
		const Offer& offer = status.offer;
		fTitle->setText(have ? Q(fApps[i].name) : QString());
		fAbout->setText(have ? Q(fApps[i].description) : QString());
		fText->setText(have ? Q(fApps[i].about) : QString());
		fText->setVisible(!fText->text().isEmpty());

		QStringList lines;
		if (have)
			lines << "Installed: " + (status.installed.empty() ? QString("no") : Q(status.installed));
		if (!offer.version.empty())
			lines << QString("Released: %1  (%2 MB)").arg(Q(offer.version)).arg(offer.size / 1048576.0, 0, 'f', 1);
		else if (status.state == State::kNoDownload)
			lines << "Released: no package for this system yet";
		if (have && !fBusy && (status.state == State::kNotInstalled || status.state == State::kUpdate)) {
			std::vector<Needed> needed;
			std::string missing;
			if (Needs(fApps, fStatus, i, needed, missing)) {
				for (const Needed& one : needed)
					lines << QString("Also installs: %1 %2  (%3 MB)").arg(Q(one.name), Q(one.offer.version))
						.arg(one.offer.size / 1048576.0, 0, 'f', 1);
			} else
				lines << Q(missing);
		}
		fVersions->setText(lines.join('\n'));

		fNotesTitle->setText(status.state == State::kUpdate ? "What changed since your version" : "Release notes");
		if (fShownNotes != Q(offer.notes)) {
			fShownNotes = Q(offer.notes);
			fNotes->setPlainText(fShownNotes);
		}
		if (!fInstalling)
			fProblem->setText(have && fFailed.first == fApps[i].id ? Q(fFailed.second) : Q(status.error));

		const bool wanted = status.state == State::kNotInstalled || status.state == State::kUpdate;
		fAction->setText(status.state == State::kUpdate ? "Update" : "Install");
		fAction->setEnabled(have && wanted && !fBusy);
		fPage->setEnabled(!offer.page.empty());
		const bool installed = have && !status.installed.empty();
		fRemove->setEnabled(installed && !fBusy);
		// (the program itself is not offered: it is open)
		fOpen->setEnabled(installed && !fInstalling && !fApps[i].noOpen && fApps[i].id != "ablyss_package_manager"
			&& !LaunchTarget(fPlatform, fApps[i].package).empty());
	}

	// starts the program its .desktop file names
	void Open()
	{
		const int i = Selected();
		if (i < 0)
			return;
		QFile entry(Q(LaunchTarget(fPlatform, fApps[i].package)));
		QString exec;
		bool hidden = false, inEntry = false;
		if (entry.open(QIODevice::ReadOnly)) {
			while (!entry.atEnd()) {
				const QString line = QString::fromUtf8(entry.readLine()).trimmed();
				if (line.startsWith('['))
					inEntry = line == "[Desktop Entry]";
				else if (inEntry && line.startsWith("Exec="))
					exec = line.mid(5);
				else if (inEntry && line == "NoDisplay=true")
					hidden = true;
			}
		}
		QStringList words = QProcess::splitCommand(exec);
		// (the places for files and addresses stay empty)
		words.removeIf([](const QString& word) { return word.size() == 2 && word.startsWith('%'); });
		if (words.isEmpty()) {
			fProblem->setText(Q(fApps[i].name) + " has nothing that says how to open it.");
			return;
		}
		const QString program = words.takeFirst();
		// (a dock or a bar is not in any menu, and a second one beside the first is not wanted)
		if (hidden && Running(QFileInfo(program).fileName())) {
			fProblem->setText(Q(fApps[i].name) + " is already running.");
			return;
		}
		if (!QProcess::startDetached(program, words))
			fProblem->setText(Q(fApps[i].name) + " could not be started.");
		else
			fProblem->setText(Q(fApps[i].name) + " was started.");
	}

	static bool Running(const QString& name)
	{
		for (const QString& pid : QDir("/proc").entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
			QFile comm("/proc/" + pid + "/comm");
			if (comm.open(QIODevice::ReadOnly) && QString::fromUtf8(comm.readAll()).trimmed() == name.left(15))
				return true;
		}
		return false;
	}

	void Remove()
	{
		const int i = Selected();
		if (i < 0 || fBusy)
			return;
		const App app = fApps[i];
		std::string name;
		bool home = false;
		if (!InstalledAs(fPlatform, app.package, name, home))
			return;
		// pacman says what it would remove, or why it will not
		const std::vector<std::string> ask = RemoveCommand(fPlatform, name, home, true);
		QProcess plan;
		plan.setProcessChannelMode(QProcess::MergedChannels);
		QStringList arguments;
		for (size_t n = 1; n < ask.size(); n++)
			arguments << Q(ask[n]);
		plan.start(Q(ask[0]), arguments);
		if (!plan.waitForFinished(20000) || plan.exitStatus() != QProcess::NormalExit || plan.exitCode() != 0) {
			fProblem->setText(Q(app.name) + " cannot be uninstalled:\n" + QString::fromUtf8(plan.readAll()).trimmed().right(600));
			return;
		}
		const QString list = QString::fromUtf8(plan.readAll()).trimmed();
		QMessageBox box(QMessageBox::Warning, "Uninstall", "Uninstall " + Q(app.name) + "?", QMessageBox::NoButton, this);
		box.setInformativeText("These packages will be removed:\n" + list);
		QPushButton* yes = box.addButton("Uninstall", QMessageBox::DestructiveRole);
		box.setDefaultButton(box.addButton(QMessageBox::Cancel));
		box.exec();
		if (box.clickedButton() != yes || fBusy)
			return;
		Stop();
		++fRound;
		fInstalling = true;
		fFailed = {};
		Busy(true);
		fList->setEnabled(false);
		fProblem->setText("Uninstalling; the desktop may ask for your password…");
		fProgress->setRange(0, 0);
		fProgress->show();
		const std::vector<std::string> command = RemoveCommand(fPlatform, name, home, false);
		auto* process = new QProcess(this);
		process->setProcessChannelMode(QProcess::MergedChannels);
		QStringList removeArguments;
		for (size_t n = 1; n < command.size(); n++)
			removeArguments << Q(command[n]);
		connect(process, &QProcess::errorOccurred, this, [this, app, process](QProcess::ProcessError e) {
			if (e == QProcess::FailedToStart) {
				Done(app, "It could not be started: " + process->errorString(), "");
				process->deleteLater();
			}
		});
		connect(process, &QProcess::finished, this, [this, app, name, process](int code, QProcess::ExitStatus how) {
			const QString output = QString::fromUtf8(process->readAll()).trimmed();
			process->deleteLater();
			if (how == QProcess::NormalExit && code == 0)
				Done(app, QString(), app.name + " was uninstalled.");
			else if (code == 126 || code == 127)
				Done(app, "Not uninstalled: permission was not given.", "");
			else
				Done(app, "Uninstalling failed:\n" + output.right(600) + "\n\nTo do it by hand:  sudo pacman -R " + Q(name), "");
		});
		process->start(Q(command[0]), removeArguments);
	}

	void Install()
	{
		const int i = Selected();
		if (i < 0 || fBusy)
			return;
		std::vector<Needed> needed;
		std::string missing;
		if (!Needs(fApps, fStatus, i, needed, missing)) {
			fProblem->setText(Q(missing));
			return;
		}
		Stop();
		const App app = fApps[i];
		const Offer offer = fStatus[i].offer;
		const unsigned round = ++fRound;
		fInstalling = true;
		fFailed = {};
		Busy(true);
		fList->setEnabled(false);
		fProblem->setText("Downloading " + Q(offer.file) + "…");
		fProgress->setRange(0, 0);
		fProgress->show();
		// what it needs comes first, the app itself last
		std::vector<Offer> offers;
		for (const Needed& one : needed)
			offers.push_back(one.offer);
		offers.push_back(offer);
		fWorker = std::thread([this, app, offers, round]() {
			std::vector<std::string> files;
			std::string error;
			long long all = 0, before = 0;
			for (const Offer& one : offers)
				all += one.size;
			int shown = -1;
			bool ok = true;
			for (size_t n = 0; ok && n < offers.size(); n++) {
				std::string file;
				ok = FetchPackage(offers[n], [this, &shown, &before, all](long long now, long long) {
					const int part = all > 0 ? static_cast<int>((before + now) * 100 / all) : 0;
					if (part != shown) {
						shown = part;
						Post([this, part]() {
							fProgress->setRange(0, 100);
							fProgress->setValue(part);
						});
					}
					return !fStop.load();
				}, file, error);
				before += offers[n].size;
				files.push_back(file);
			}
			Post([this, app, ok, files, error, round]() {
				if (round != fRound)
					return;
				if (ok)
					RunInstaller(app, files);
				else
					Done(app, Q(error));
			});
		});
	}

	void RunInstaller(const App& app, const std::vector<std::string>& files)
	{
		fProblem->setText("The download is correct (SHA-256). Installing; the desktop may ask for your password…");
		fProgress->setRange(0, 0);
		const std::vector<std::string> command = InstallCommand(fPlatform, files);
		auto* process = new QProcess(this);
		process->setProcessChannelMode(QProcess::MergedChannels);
		QStringList arguments;
		for (size_t i = 1; i < command.size(); i++)
			arguments << Q(command[i]);
		connect(process, &QProcess::errorOccurred, this, [this, app, process](QProcess::ProcessError e) {
			if (e == QProcess::FailedToStart) {
				Done(app, "The installer could not be started: " + process->errorString());
				process->deleteLater();
			}
		});
		connect(process, &QProcess::finished, this, [this, app, process, files](int code, QProcess::ExitStatus how) {
			const QString output = QString::fromUtf8(process->readAll()).trimmed();
			process->deleteLater();
			if (how == QProcess::NormalExit && code == 0) {
				for (const std::string& file : files)
					QFile::remove(Q(file));
				Done(app, QString());
				if (app.id == "hdesktop")
					OfferDockRestart();
			} else if (code == 126 || code == 127) {
				Done(app, "Not installed: permission was not given.");
			} else {
				QString byHand = "sudo pacman -U";
				for (const std::string& file : files)
					byHand += " " + Q(file);
				Done(app, "The installation failed:\n" + output.right(600) + "\n\nTo do it by hand:  " + byHand);
			}
		});
		process->start(Q(command[0]), arguments);
	}

	// the hDesktop that is running from the installed file (replaced or not); 0: none
	static qint64 RunningDock()
	{
		for (const QString& pid : QDir("/proc").entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
			const QString file = QFile::symLinkTarget("/proc/" + pid + "/exe");
			if (file == kDockFile || file == QString(kDockFile) + " (deleted)")
				return pid.toLongLong();
		}
		return 0;
	}

	// after an installation: asks whether the dock that is running may be restarted now, and does it
	void OfferDockRestart()
	{
		const qint64 pid = RunningDock();
		if (pid <= 0)
			return;
		QMessageBox box(QMessageBox::Question, "Restart hDesktop", "hDesktop was installed. Restart it now?",
			QMessageBox::NoButton, this);
		box.setInformativeText("The one that is running is still the old version.");
		QPushButton* yes = box.addButton("Restart Now", QMessageBox::AcceptRole);
		box.addButton("Later", QMessageBox::RejectRole);
		box.setDefaultButton(yes);
		box.exec();
		// (it may have ended, or been restarted by other hands, while the question stood)
		if (box.clickedButton() != yes || RunningDock() != pid)
			return;
		QStringList arguments;
		QFile cmdline(QString("/proc/%1/cmdline").arg(pid));
		if (cmdline.open(QIODevice::ReadOnly)) {
			for (const QByteArray& one : cmdline.readAll().split('\0'))
				arguments << QString::fromLocal8Bit(one);
		}
		// (the first is the program's name, the last is what follows the closing zero)
		if (!arguments.isEmpty())
			arguments.removeFirst();
		if (!arguments.isEmpty() && arguments.last().isEmpty())
			arguments.removeLast();
		if (::kill(static_cast<pid_t>(pid), SIGTERM) != 0) {
			Say("hdesktop", "hDesktop could not be asked to quit. Quit it and start it again to use the new version.");
			return;
		}
		fRestarting = true;
		Say("hdesktop", "Restarting hDesktop…");
		auto* wait = new QTimer(this);
		auto* tries = new int(0);
		connect(wait, &QTimer::timeout, this, [this, wait, tries, pid, arguments]() {
			const bool running = RunningDock() == pid;
			if (running && ++*tries < 75)
				return;
			wait->stop();
			wait->deleteLater();
			delete tries;
			fRestarting = false;
			if (running)
				Say("hdesktop", "hDesktop did not quit. Quit it and start it again to use the new version.");
			else if (StartDock(arguments))
				Say("hdesktop", "hDesktop was installed and restarted.");
			else
				Say("hdesktop", "hDesktop could not be started. Start it from the applications menu.");
		});
		wait->start(200);
	}

	// (in a unit of its own where systemd is there, so that it does not live and end with this program)
	static bool StartDock(const QStringList& arguments)
	{
		const QString runner = QStandardPaths::findExecutable("systemd-run");
		if (!runner.isEmpty()) {
			const QStringList words = QStringList{"--user", "--collect", "--quiet", "-p", "KillMode=process", "--", kDockFile}
				+ arguments;
			if (QProcess::execute(runner, words) == 0)
				return true;
		}
		return QProcess::startDetached(kDockFile, arguments, QDir::homePath());
	}

	// what stands under an app until the next installation
	void Say(const std::string& id, const QString& text)
	{
		fFailed = {id, text.toStdString()};
		Show();
	}

	void Done(const App& app, const QString& problem, const std::string& said = "")
	{
		fInstalling = false;
		fProgress->hide();
		fList->setEnabled(true);
		fFailed = {app.id, problem.toStdString()};
		if (problem.isEmpty())
			fFailed.second = !said.empty() ? said
				: app.name + " was installed. A copy that is running keeps the old version until it is restarted.";
		fBusy = false;
		Load(false);
	}

	const Platform fPlatform = CurrentPlatform();
	const std::string fCatalog;
	std::vector<App> fApps;
	std::vector<Status> fStatus;
	std::pair<std::string, std::string> fFailed;		// what to say about an app that was just installed, or was not
	QString fWarning, fShownNotes;
	std::thread fWorker;
	std::atomic<bool> fStop{false};
	unsigned fRound = 0;				// answers of an abandoned look are dropped
	bool fBusy = false, fInstalling = false, fRestarting = false;

	QTreeWidget* fList;
	QLabel* fTitle;
	QLabel* fAbout;
	QLabel* fText;
	QLabel* fVersions;
	QLabel* fProblem;
	QLabel* fSummary;
	QLabel* fNotesTitle;
	QPlainTextEdit* fNotes;
	QProgressBar* fProgress;
	QPushButton* fPage;
	QPushButton* fRefresh;
	QPushButton* fAction;
	QPushButton* fOpen;
	QPushButton* fRemove;
};

static int List(const char* program)
{
	const Platform platform = CurrentPlatform();
	std::vector<App> apps;
	std::string warning, error;
	if (!LoadCatalog(platform, InstalledCatalog(program), apps, warning, error)) {
		fprintf(stderr, "%s\n", error.c_str());
		return 1;
	}
	if (!warning.empty())
		fprintf(stderr, "%s\n", warning.c_str());
	std::vector<Status> statuses;
	for (const App& app : apps) {
		const Status status = Check(app, platform, false);
		printf("%-24s %-20s installed %-24s released %s\n", app.name.c_str(), StateText(status).toUtf8().constData(),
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

int main(int argc, char** argv)
{
	NetInit();
	if (argc > 1 && strcmp(argv[1], "--list") == 0) {
		QCoreApplication application(argc, argv);
		return List(argv[0]);
	}
	QApplication application(argc, argv);
	QApplication::setApplicationName("ablyss_package_manager");
	QApplication::setDesktopFileName("ablyss_package_manager");
	// (the installed icon; beside the program in a build folder)
	QApplication::setWindowIcon(QIcon::fromTheme("ablyss_package_manager", QIcon(QFileInfo(QString::fromLocal8Bit(argv[0])).absolutePath() + "/ablyss_package_manager.svg")));
	Window window(InstalledCatalog(argv[0]));
	window.show();
	return application.exec();
}
