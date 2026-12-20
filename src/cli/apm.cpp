// apm: the package manager without a window, for scripts and for the first start of a new system.
//
//   apm list                      what the catalog has for this system, what is installed, what is released
//   apm install NAME...           download (checked against GitHub's SHA-256) and install apps and what they need
//   apm update [NAME...]          the same for the apps that have a newer release (all installed ones if no name)
//   apm --catalog FILE ...        use this catalog file when the repository cannot be reached
//   apm --fresh ...               ask GitHub again instead of using an answer from the last half hour
//   apm --dry-run install ...     say what would be installed, and change nothing
//
// NAME is an app's id, its package name or its name in the catalog. Run as root it installs directly; run as a
// user the install command asks for permission as the window does. One line per step goes to standard output,
// starting with "apm: ", so a script can show them: "apm: 2/5 pe 2.5.0+git92f20d8-6 installing". The exit status
// is 0 when everything asked for is installed, 1 when something failed (the others are still installed), 2 for a
// mistake in the command, 3 when the only failures are names that are not in the catalog (trying again will not help).
#include "manager.h"
#include "net.h"
#include "platform.h"

#include <errno.h>
#include <spawn.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

extern char** environ;

using namespace ablyss_package_manager;

namespace {

// the catalog that comes with the program: its own package's, or the window's
const char* kCatalogFiles[] = {"/usr/share/apm/catalog.json", "/system/data/ablyss_package_manager/catalog.json"};

std::string InstalledCatalog()
{
	for (const char* file : kCatalogFiles) {
		if (access(file, R_OK) == 0)
			return file;
	}
	return kCatalogFiles[0];
}

std::string Lower(std::string text)
{
	std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return (char)tolower(c); });
	return text;
}

int Find(const std::vector<App>& apps, const std::string& name)
{
	const std::string wanted = Lower(name);
	for (size_t i = 0; i < apps.size(); i++) {
		if (Lower(apps[i].id) == wanted || Lower(apps[i].package) == wanted || Lower(apps[i].name) == wanted)
			return (int)i;
	}
	return -1;
}

// the app and the apps it needs, as indexes into the catalog
void Closure(const std::vector<App>& apps, size_t index, std::vector<size_t>& into)
{
	if (std::find(into.begin(), into.end(), index) != into.end())
		return;
	into.push_back(index);
	for (const std::string& id : apps[index].needs) {
		const int other = Find(apps, id);
		if (other >= 0)
			Closure(apps, (size_t)other, into);
	}
}

const char* StateName(const Status& status)
{
	switch (status.state) {
		case State::kNotInstalled: return "not installed";
		case State::kUpdate: return "update available";
		case State::kCurrent: return "up to date";
		case State::kNewer: return "newer than released";
		case State::kNoDownload: return status.installed.empty() ? "no download yet" : "installed";
		default: return "unknown";
	}
}

// Runs a command with the output going where ours goes. 0: it ended well.
int Run(std::vector<std::string> command)
{
	if (geteuid() == 0 && !command.empty()
		&& (command[0] == "pkexec" || (command[0].size() >= 7 && command[0].compare(command[0].size() - 7, 7, "/pkexec") == 0)))
		command.erase(command.begin());
	std::vector<char*> argv;
	for (std::string& word : command)
		argv.push_back(&word[0]);
	argv.push_back(nullptr);
	fflush(stdout);
	pid_t pid;
	if (posix_spawn(&pid, argv[0], nullptr, nullptr, argv.data(), environ) != 0)
		return 127;
	int status = 0;
	while (waitpid(pid, &status, 0) < 0) {
		if (errno != EINTR)
			return 127;
	}
	return WIFEXITED(status) ? WEXITSTATUS(status) : 128;
}

struct Options {
	std::string catalog = InstalledCatalog();
	bool fresh = false;
	bool dryRun = false;
};

bool Load(const Options& options, const Platform& platform, std::vector<App>& apps)
{
	std::string warning, error;
	if (!LoadCatalog(platform, options.catalog, apps, warning, error)) {
		fprintf(stderr, "apm: %s\n", error.c_str());
		return false;
	}
	if (!warning.empty())
		fprintf(stderr, "apm: %s\n", warning.c_str());
	return true;
}

int List(const Options& options)
{
	const Platform platform = CurrentPlatform();
	std::vector<App> apps;
	if (!Load(options, platform, apps))
		return 1;
	for (const App& app : apps) {
		const Status status = Check(app, platform, options.fresh);
		printf("%-22s %-28s %-18s installed %-22s released %s\n", app.id.c_str(), app.package.c_str(), StateName(status),
			status.installed.empty() ? "-" : status.installed.c_str(),
			status.offer.version.empty() ? "-" : status.offer.version.c_str());
	}
	return 0;
}

// One step of the work: an app's package to fetch and install.
struct Step {
	std::string name;
	Offer offer;
	bool home = false;
	std::string file;
};

int Install(const Options& options, const std::vector<std::string>& names, bool update)
{
	const Platform platform = CurrentPlatform();
	std::vector<App> apps;
	if (!Load(options, platform, apps))
		return 1;

	// the apps asked for (an update with no name: every installed one that has a newer release)
	std::vector<size_t> wanted;
	std::vector<Status> status(apps.size());
	std::vector<bool> checked(apps.size(), false);
	auto look = [&](size_t i) {
		if (!checked[i]) {
			status[i] = Check(apps[i], platform, options.fresh);
			checked[i] = true;
		}
	};
	int failed = 0, unknown = 0;
	if (names.empty()) {
		if (!update) {
			fprintf(stderr, "apm: install needs the name of an app (apm list shows them)\n");
			return 2;
		}
		for (size_t i = 0; i < apps.size(); i++) {
			if (InstalledVersion(platform, apps[i].package).empty())
				continue;
			look(i);
			if (status[i].state == State::kUpdate)
				wanted.push_back(i);
		}
	} else {
		for (const std::string& name : names) {
			const int index = Find(apps, name);
			if (index < 0) {
				printf("apm: %s failed: not in the list of apps for this system\n", name.c_str());
				failed++;
				unknown++;
				continue;
			}
			if (std::find(wanted.begin(), wanted.end(), (size_t)index) == wanted.end())
				wanted.push_back((size_t)index);
		}
	}

	// what goes on, in the order it goes on: what an app needs before the app
	std::vector<Step> steps;
	auto have = [&](const std::string& package) {
		for (const Step& step : steps) {
			if (step.name == package)
				return true;
		}
		return false;
	};
	for (size_t index : wanted) {
		std::vector<size_t> all;
		Closure(apps, index, all);
		for (size_t i : all)
			look(i);
		const Status& own = status[index];
		if (own.state == State::kCurrent || own.state == State::kNewer
			|| (own.state == State::kNoDownload && !own.installed.empty())) {
			printf("apm: %s %s already installed\n", apps[index].package.c_str(), own.installed.c_str());
			continue;
		}
		if (own.state != State::kNotInstalled && own.state != State::kUpdate) {
			printf("apm: %s failed: %s\n", apps[index].package.c_str(),
				own.error.empty() ? "no release has a package for this system" : own.error.c_str());
			failed++;
			continue;
		}
		std::vector<Needed> needed;
		std::string missing;
		if (!Needs(apps, status, index, needed, missing)) {
			printf("apm: %s failed: %s\n", apps[index].package.c_str(), missing.c_str());
			failed++;
			continue;
		}
		for (const Needed& one : needed) {
			if (!have(one.name))
				steps.push_back({one.name, one.offer, false, ""});
		}
		if (!have(apps[index].package))
			steps.push_back({apps[index].package, own.offer, apps[index].home, ""});
	}

	if (options.dryRun) {
		for (size_t n = 0; n < steps.size(); n++)
			printf("apm: %zu/%zu %s %s would be installed\n", n + 1, steps.size(), steps[n].name.c_str(),
				steps[n].offer.version.c_str());
		if (steps.empty() && failed == 0)
			printf("apm: nothing to do\n");
		return failed == 0 ? 0 : (failed == unknown ? 3 : 1);
	}

	// fetch every file first: nothing is taken off or put on while a download could still fail
	std::vector<bool> fetched(steps.size(), false);
	for (size_t n = 0; n < steps.size(); n++) {
		Step& step = steps[n];
		printf("apm: %zu/%zu %s %s downloading\n", n + 1, steps.size(), step.name.c_str(), step.offer.version.c_str());
		fflush(stdout);
		std::string error;
		if (FetchPackage(step.offer, [](long long, long long) { return true; }, step.file, error))
			fetched[n] = true;
		else {
			printf("apm: %zu/%zu %s failed: %s\n", n + 1, steps.size(), step.name.c_str(), error.c_str());
			failed++;
		}
	}
	for (size_t n = 0; n < steps.size(); n++) {
		const Step& step = steps[n];
		if (!fetched[n])
			continue;
		printf("apm: %zu/%zu %s %s installing\n", n + 1, steps.size(), step.name.c_str(), step.offer.version.c_str());
		fflush(stdout);
		if (Run(InstallCommand(platform, {step.file}, false, step.home)) == 0)
			printf("apm: %zu/%zu %s %s done\n", n + 1, steps.size(), step.name.c_str(), step.offer.version.c_str());
		else {
			printf("apm: %zu/%zu %s failed: the install command did not finish\n", n + 1, steps.size(), step.name.c_str());
			failed++;
		}
	}
	if (steps.empty() && failed == 0)
		printf("apm: nothing to do\n");
	return failed == 0 ? 0 : (failed == unknown ? 3 : 1);
}

void Usage()
{
	fprintf(stderr,
		"usage: apm [--catalog FILE] [--fresh] list\n"
		"       apm --dry-run install NAME...\n"
		"       apm [--catalog FILE] [--fresh] install NAME...\n"
		"       apm [--catalog FILE] [--fresh] update [NAME...]\n");
}

}	// namespace

int main(int argc, char** argv)
{
	Options options;
	std::vector<std::string> words;
	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--fresh") == 0)
			options.fresh = true;
		else if (strcmp(argv[i], "--dry-run") == 0)
			options.dryRun = true;
		else if (strcmp(argv[i], "--catalog") == 0 && i + 1 < argc)
			options.catalog = argv[++i];
		else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
			Usage();
			return 0;
		} else
			words.push_back(argv[i]);
	}
	if (words.empty()) {
		Usage();
		return 2;
	}
	NetInit();
	const std::string command = words[0];
	words.erase(words.begin());
	if (command == "list" && words.empty())
		return List(options);
	if (command == "install")
		return Install(options, words, false);
	if (command == "update")
		return Install(options, words, true);
	Usage();
	return 2;
}
