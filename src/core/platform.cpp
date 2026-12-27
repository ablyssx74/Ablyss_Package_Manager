#include "platform.h"

#include "version.h"

#include <sys/stat.h>
#include <sys/types.h>
#include <sys/utsname.h>

#include <dirent.h>
#include <strings.h>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <cctype>

#ifdef __HAIKU__
#include <TypeConstants.h>
#include <fs_attr.h>
#endif
#include <fcntl.h>
#include <limits.h>
#include <unistd.h>

namespace ablyss_package_manager {

#if defined(__VOS__)
// VERSION_CODENAME of /etc/os-release
static std::string DebianCodename()
{
	std::string name;
	FILE* file = fopen("/etc/os-release", "r");
	if (file == nullptr)
		return name;
	char line[256];
	while (fgets(line, sizeof(line), file) != nullptr) {
		if (strncmp(line, "VERSION_CODENAME=", 17) != 0)
			continue;
		for (const char* c = line + 17; *c != '\0' && *c != '\n'; c++) {
			if (*c != '"')
				name += *c;
		}
	}
	fclose(file);
	return name;
}
#endif

Platform CurrentPlatform()
{
#if defined(__VOS__)
	// Vitruvian: Haiku's programming interface on Debian, so .deb packages. (Its build flags do not define __HAIKU__.)
	return {"vitruvian", "amd64", ".deb", "Vitruvian", DebianCodename()};
#elif defined(__HAIKU__)
#if defined(__x86_64__)
	return {"haiku", "x86_64", ".hpkg", "Haiku (64 bit)"};
#elif __GNUC__ == 2
	return {"haiku", "x86_gcc2", ".hpkg", "Haiku (32 bit)"};
#else
	// (the newer compiler's side of 32 bit Haiku: the programs there are packaged for x86_gcc2 all the same)
	return {"haiku", "x86_gcc2", ".hpkg", "Haiku (32 bit)"};
#endif
#else
#if defined(__x86_64__)
	return {"arch", "x86_64", ".pkg.tar.zst", "Arch Linux / CachyOS"};
#else
	return {"arch", "aarch64", ".pkg.tar.zst", "Arch Linux (ARM)"};
#endif
#endif
}

bool IsPackageName(const std::string& name)
{
	if (name.empty() || name.size() > 128 || name[0] == '-' || name[0] == '.')
		return false;
	for (const char c : name) {
		if (!isalnum(static_cast<unsigned char>(c)) && c != '.' && c != '_' && c != '+' && c != '-')
			return false;
	}
	return true;
}

// The new, stateless V\OS: /usr and /system are read-only and apps are added as "bundles" with vos-bundle (the old V\OS is
// Debian with apt). It is told by that program and by /data being a disk of its own, where the bundles are kept; the
// registry there is readable by everyone.
static const char* const kBundles = "/data/bundles";

static bool Stateless()
{
	static int known = -1;
	if (known < 0) {
		struct stat root, data;
		known = access("/usr/bin/vos-bundle", X_OK) == 0 && stat("/", &root) == 0 && stat("/data", &data) == 0
			&& root.st_dev != data.st_dev && stat(kBundles, &root) == 0 && S_ISDIR(root.st_mode);
	}
	return known == 1;
}

bool StatelessSystem()
{
	return Stateless();
}

// A line of the registry's file for a bundle ("info": name=, version=, ...; "files": one path in a line); the file when the
// bundle is not installed.
static FILE* OpenBundleFile(const std::string& package, const char* file)
{
	return fopen((std::string(kBundles) + "/" + package + "/" + file).c_str(), "r");
}

static std::string BundleVersion(const std::string& package)
{
	FILE* info = OpenBundleFile(package, "info");
	if (info == nullptr)
		return "";
	std::string version;
	char line[512];
	while (fgets(line, sizeof(line), info) != nullptr) {
		if (strncmp(line, "version=", 8) == 0)
			version.assign(line + 8, strcspn(line + 8, "\r\n"));
	}
	fclose(info);
	return version;
}

std::string InstalledVersion(const Platform& platform, const std::string& package)
{
	if (!IsPackageName(package))
		return "";
	std::string best;
	if (platform.target == "vitruvian") {
		// (on the stateless system an app is a bundle; what the image came with is still dpkg's)
		if (Stateless()) {
			const std::string version = BundleVersion(package);
			if (!version.empty())
				return version;
		}
		// (the name was checked above: nothing in it means anything to the shell)
		FILE* pipe = popen(("LC_ALL=C dpkg-query -W -f='${db:Status-Status} ${Version}\\n' -- " + package
			+ " 2>/dev/null").c_str(), "r");
		if (pipe == nullptr)
			return "";
		char line[512];
		while (fgets(line, sizeof(line), pipe) != nullptr) {
			// (a removed package is still known to dpkg, as "config-files" or "not-installed")
			if (strncmp(line, "installed ", 10) == 0)
				best.assign(line + 10, strcspn(line + 10, "\r\n"));
		}
		pclose(pipe);
		return best;
	}
	if (platform.target == "haiku") {
		// the packages that are installed are the files in these two folders
		const char* folders[] = {"/boot/system/packages", "/boot/home/config/packages"};
		for (const char* folder : folders) {
			DIR* dir = opendir(folder);
			if (dir == nullptr)
				continue;
			while (const dirent* entry = readdir(dir)) {
				PackageFile file;
				// (without regard to capitals: pkgman names an installed file after the package's own name, which is in small
				// letters, "haikupacman", while a file copied there by hand keeps the release's "HaikuPacman")
				if (ParsePackageFile(entry->d_name, platform.suffix, file) && strcasecmp(file.name.c_str(), package.c_str()) == 0
					&& (best.empty() || CompareVersions(file.version, best) > 0))
					best = file.version;
			}
			closedir(dir);
		}
		return best;
	}
	// (the name was checked above: nothing in it means anything to the shell)
	FILE* pipe = popen(("LC_ALL=C pacman -Q -- " + package + " 2>/dev/null").c_str(), "r");
	if (pipe == nullptr)
		return "";
	char line[512];
	while (fgets(line, sizeof(line), pipe) != nullptr) {
		const std::string text(line);
		const size_t space = text.find(' ');
		// (pacman also answers with a package that merely provides the name: only the name itself counts)
		if (space != std::string::npos && text.substr(0, space) == package)
			best = text.substr(space + 1, text.find_last_not_of("\r\n") - space);
	}
	pclose(pipe);
	return best;
}

int RenkuRevision()
{
#ifdef ABLYSS_PACKAGE_MANAGER_TEST_RENKU
	return ABLYSS_PACKAGE_MANAGER_TEST_RENKU;
#elif defined(__HAIKU__)
	// RenkuOS says so by a folder in the system's data folder (its uname says Haiku too)
	struct stat info;
	if (stat("/boot/system/data/renkuos", &info) != 0)
		return 0;
	struct utsname name;
	if (uname(&name) != 0)
		return 0;
	const char* plus = strchr(name.version, '+');
	return plus != nullptr ? atoi(plus + 1) : 0;
#else
	return 0;
#endif
}

std::vector<std::string> InstallCommand(const Platform& platform, const std::vector<std::string>& files, bool ask, bool home)
{
	std::vector<std::string> command;
#ifdef ABLYSS_PACKAGE_MANAGER_TEST_INSTALL
	(void)platform;
	command = {ABLYSS_PACKAGE_MANAGER_TEST_INSTALL};
	if (ask)
		command.push_back("ask");
#else
	if (platform.target == "haiku") {
		command = {"/bin/pkgman", "install"};
		if (home)
			command.push_back("-H");
		if (!ask)
			command.push_back("-y");
	} else if (platform.target == "vitruvian" && Stateless()) {
		// (a bundle at a time: vos-bundle takes one file, and fetches what the package depends on itself. It has no update: an
		// app that is installed is taken off first, and then the new one goes on. A newer vos-bundle keeps a library that
		// something needs, unless told --force; an older one does not know the word)
		command = {"/usr/bin/pkexec", "/bin/sh", "-c",
			"o=; if grep -q -e --force /usr/bin/vos-bundle; then o=--force; fi; "
			"for f in \"$@\"; do n=$(/usr/bin/dpkg-deb -f \"$f\" Package) || exit 1; "
			"if [ -d /data/bundles/\"$n\" ]; then /usr/bin/vos-bundle remove $o \"$n\" || exit 1; fi; "
			"/usr/bin/vos-bundle install \"$f\" || exit 1; done",
			"vos-bundle"};
	} else if (platform.target == "vitruvian")
		// (apt, not dpkg: what the package depends on is fetched with it. A file is told from a name by its path)
		command = {"/usr/bin/pkexec", "/usr/bin/apt-get", "install", "-y"};
	else
		command = {"pkexec", "pacman", "-U", "--noconfirm", "--"};
#endif
	command.insert(command.end(), files.begin(), files.end());
	return command;
}

// the package file that is installed (Haiku): its name in one of the two package folders
static bool InstalledFile(const Platform& platform, const std::string& package, PackageFile& found, std::string& fileName,
	bool& home)
{
	const char* folders[] = {"/boot/system/packages", "/boot/home/config/packages"};
	bool any = false;
	for (int i = 0; i < 2; i++) {
		DIR* dir = opendir(folders[i]);
		if (dir == nullptr)
			continue;
		while (const dirent* entry = readdir(dir)) {
			PackageFile file;
			if (ParsePackageFile(entry->d_name, platform.suffix, file) && strcasecmp(file.name.c_str(), package.c_str()) == 0
				&& (!any || CompareVersions(file.version, found.version) > 0)) {
				any = true;
				found = file;
				fileName = entry->d_name;
				home = i == 1;
			}
		}
		closedir(dir);
	}
	return any;
}

bool InstalledAs(const Platform& platform, const std::string& package, std::string& name, bool& home)
{
	home = false;
	if (!IsPackageName(package))
		return false;
	if (platform.target == "haiku") {
		PackageFile found;
		std::string file;
		if (!InstalledFile(platform, package, found, file, home))
			return false;
		name = found.name;
		return IsPackageName(name);
	}
	// (Debian and Arch: an installed package goes by its name)
	name = package;
	return !InstalledVersion(platform, package).empty();
}

#ifdef __HAIKU__
// whether a file belongs to the package whose file is named: packagefs says so in an attribute of every file
static bool FromPackage(const std::string& path, const std::string& packageFile)
{
	const int file = open(path.c_str(), O_RDONLY);
	if (file < 0)
		return false;
	char value[B_PATH_NAME_LENGTH] = {};
	const ssize_t got = fs_read_attr(file, "SYS:PACKAGE_FILE", B_STRING_TYPE, 0, value, sizeof(value) - 1);
	close(file);
	return got > 0 && packageFile == value;
}

// the first program in a folder that belongs to the package (a link is followed)
static std::string ProgramIn(const std::string& folder, const std::string& packageFile, const std::string& package)
{
	DIR* dir = opendir(folder.c_str());
	if (dir == nullptr)
		return "";
	std::string best;
	while (const dirent* entry = readdir(dir)) {
		if (entry->d_name[0] == '.')
			continue;
		const std::string path = folder + "/" + entry->d_name;
		char real[PATH_MAX];
		struct stat info;
		if (realpath(path.c_str(), real) == nullptr || stat(real, &info) != 0 || !S_ISREG(info.st_mode)
			|| (info.st_mode & 0111) == 0 || !FromPackage(real, packageFile))
			continue;
		// (of several, the one named like the package; failing that the first by name, whatever order they are read in)
		if (strcasecmp(entry->d_name, package.c_str()) == 0) {
			best = real;
			break;
		}
		if (best.empty() || strcasecmp(real, best.c_str()) < 0)
			best = real;
	}
	closedir(dir);
	return best;
}
#endif

std::string LaunchTarget(const Platform& platform, const std::string& package)
{
	if (!IsPackageName(package))
		return "";
#ifdef __HAIKU__
	PackageFile found;
	std::string file;
	bool home = false;
	if (!InstalledFile(platform, package, found, file, home))
		return "";
	const std::string root = home ? "/boot/home/config" : "/boot/system";
	std::string program = ProgramIn(root + "/data/deskbar/menu/Applications", file, package);
	if (program.empty())
		program = ProgramIn(root + "/data/deskbar/menu/Preferences", file, package);
	if (program.empty())
		program = ProgramIn(root + "/apps", file, package);
	return program;
#elif defined(__VOS__)
	(void)platform;
	// (a bundle's files are in the registry; anything else is dpkg's)
	FILE* pipe = Stateless() ? OpenBundleFile(package, "files") : nullptr;
	const bool bundle = pipe != nullptr;
	if (!bundle)
		pipe = popen(("LC_ALL=C dpkg-query -L -- " + package + " 2>/dev/null").c_str(), "r");
	if (pipe == nullptr)
		return "";
	// the entry in the Deskbar's menu if there is one, else the program in apps or preferences; of several, the one named
	// like the package
	std::string best;
	int bestRank = 0;
	char line[PATH_MAX];
	while (fgets(line, sizeof(line), pipe) != nullptr) {
		const std::string path(line, strcspn(line, "\r\n"));
		const size_t slash = path.rfind('/');
		if (slash == std::string::npos)
			continue;
		const std::string folder = path.substr(0, slash);
		int rank = 0;
		if (folder == "/system/data/deskbar/menu/Applications" || folder == "/system/data/deskbar/menu/Preferences")
			rank = 4;
		else if (folder == "/system/apps" || folder == "/system/preferences")
			rank = 2;
		else
			continue;
		if (strcasecmp(path.c_str() + slash + 1, package.c_str()) == 0)
			rank++;
		char real[PATH_MAX];
		struct stat info;
		if (rank <= bestRank || realpath(path.c_str(), real) == nullptr || stat(real, &info) != 0
			|| !S_ISREG(info.st_mode) || (info.st_mode & 0111) == 0)
			continue;
		best = real;
		bestRank = rank;
	}
	if (bundle)
		fclose(pipe);
	else
		pclose(pipe);
	return best;
#else
	(void)platform;
	FILE* pipe = popen(("LC_ALL=C pacman -Qlq -- " + package + " 2>/dev/null").c_str(), "r");
	if (pipe == nullptr)
		return "";
	std::string shown, hidden;
	char line[PATH_MAX];
	while (fgets(line, sizeof(line), pipe) != nullptr) {
		std::string path(line, strcspn(line, "\r\n"));
		const std::string folder = "/usr/share/applications/";
		if (path.compare(0, folder.size(), folder) != 0 || path.size() < folder.size() + 9
			|| path.compare(path.size() - 8, 8, ".desktop") != 0)
			continue;
		FILE* entry = fopen(path.c_str(), "r");
		if (entry == nullptr)
			continue;
		bool noDisplay = false;
		char text[4096];
		while (fgets(text, sizeof(text), entry) != nullptr)
			noDisplay = noDisplay || strncmp(text, "NoDisplay=true", 14) == 0;
		fclose(entry);
		std::string& slot = noDisplay ? hidden : shown;
		if (slot.empty())
			slot = path;
	}
	pclose(pipe);
	return shown.empty() ? hidden : shown;
#endif
}

std::vector<std::string> SimulateCommand(const std::vector<std::string>& files)
{
	// (the stateless system: an app is a bundle of its own and brings no change to the system, so there is nothing to ask)
	if (Stateless())
		return {"/bin/true"};
	std::vector<std::string> command = {"/usr/bin/apt-get", "-s", "install"};
	command.insert(command.end(), files.begin(), files.end());
	return command;
}

InstallPlan ReadInstallPlan(const std::string& output)
{
	// "Inst name [installed] (new where [arch])" and "Remv name [installed]", a line for each
	InstallPlan plan;
	size_t start = 0;
	while (start < output.size()) {
		size_t end = output.find('\n', start);
		if (end == std::string::npos)
			end = output.size();
		const std::string line = output.substr(start, end - start);
		start = end + 1;
		if (line.compare(0, 10, "Inst vos [") == 0) {
			const size_t close = line.find(']', 10), open = line.find('(', 10);
			if (close != std::string::npos && open != std::string::npos) {
				plan.systemFrom = line.substr(10, close - 10);
				plan.systemTo = line.substr(open + 1, line.find(' ', open) - open - 1);
			}
		} else if (line.compare(0, 5, "Remv ") == 0) {
			const size_t close = line.find(']');
			plan.removed.push_back(line.substr(5, close == std::string::npos ? std::string::npos : close - 4));
		}
	}
	return plan;
}

std::vector<std::string> RemoveCommand(const Platform& platform, const std::string& name, bool home, bool ask)
{
	std::vector<std::string> command;
#ifdef ABLYSS_PACKAGE_MANAGER_TEST_REMOVE
	(void)platform;
	command = {ABLYSS_PACKAGE_MANAGER_TEST_REMOVE, ask ? "ask" : "remove"};
	(void)home;
#else
	if (platform.target == "haiku") {
		command = {"/bin/pkgman", "uninstall"};
		if (home)
			command.push_back("-H");
		if (!ask)
			command.push_back("-y");
	} else if (platform.target == "vitruvian" && Stateless()) {
		// (a bundle goes by itself, and the space comes back; nothing to simulate: the answer is "Remv <name>")
		if (ask)
			command = {"/bin/echo", "Remv"};
		else
			command = {"/usr/bin/pkexec", "/usr/bin/vos-bundle", "remove"};
	} else if (platform.target == "vitruvian") {
		// (simulating needs no rights: apt-get -s only says what it would do, in lines beginning "Remv ")
		if (ask)
			command = {"/usr/bin/apt-get", "-s", "remove"};
		else
			command = {"/usr/bin/pkexec", "/usr/bin/apt-get", "remove", "-y"};
	} else if (ask)
		command = {"pacman", "-R", "--print", "--print-format", "%n", "--"};
	else
		command = {"pkexec", "pacman", "-R", "--noconfirm", "--"};
#endif
	command.push_back(name);
	return command;
}

#ifdef __HAIKU__
#ifdef ABLYSS_PACKAGE_MANAGER_TEST_ADMIN
static const char* const kAdministrative = ABLYSS_PACKAGE_MANAGER_TEST_ADMIN;
#else
static const char* const kAdministrative = "/boot/system/packages/administrative";
#endif

static bool FinishedDownload(const std::string& path)
{
	const int file = open(path.c_str(), O_RDONLY);
	if (file < 0)
		return false;
	bool finished = false;
	const ssize_t got = fs_read_attr(file, "Meta:DownloadCompleted", B_BOOL_TYPE, 0, &finished, sizeof(finished));
	close(file);
	return got == static_cast<ssize_t>(sizeof(finished)) && finished;
}
#endif

std::vector<std::string> Leftovers(const std::string& plan)
{
	std::vector<std::string> found;
#ifdef __HAIKU__
	// "    install package name-version from repository HaikuPorts"
	std::vector<std::string> wanted;
	const std::string mark = "install package ";
	for (size_t at = plan.find(mark); at != std::string::npos; at = plan.find(mark, at + 1)) {
		const size_t start = at + mark.size();
		const size_t end = plan.find(" from repository ", start);
		if (end == std::string::npos || plan.find('\n', start) < end)
			continue;
		const std::string package = plan.substr(start, end - start);
		bool plain = !package.empty();
		for (const char c : package)
			plain = plain && (isalnum(static_cast<unsigned char>(c)) || strchr("._+-~", c) != nullptr);
		if (plain)
			wanted.push_back(package + "-");
	}
	DIR* folders = opendir(kAdministrative);
	if (folders == nullptr)
		return found;
	while (const dirent* folder = readdir(folders)) {
		if (folder->d_name[0] == '.')
			continue;
		const std::string path = std::string(kAdministrative) + "/" + folder->d_name;
		DIR* inside = opendir(path.c_str());
		if (inside == nullptr)
			continue;
		while (const dirent* entry = readdir(inside)) {
			const std::string name = entry->d_name;
			for (const std::string& start : wanted) {
				// (after the version come only the architecture and ".hpkg")
				if (name.size() > start.size() + 5 && name.compare(0, start.size(), start) == 0
					&& name.compare(name.size() - 5, 5, ".hpkg") == 0 && name.find('-', start.size()) == std::string::npos
					&& !FinishedDownload(path + "/" + name)) {
					found.push_back(path + "/" + name);
					break;
				}
			}
		}
		closedir(inside);
	}
	closedir(folders);
#else
	(void)plan;
#endif
	return found;
}

bool SetAside(const std::vector<std::string>& files, size_t& moved, std::string& folder, std::string& error)
{
	moved = 0;
	const char* home = getenv("HOME");
	folder = std::string(home != nullptr ? home : "/boot/home") + "/stale-packages";
	mkdir(folder.c_str(), 0755);
	for (const std::string& file : files) {
		const size_t name = file.rfind('/');
		const size_t parent = name == std::string::npos || name == 0 ? std::string::npos : file.rfind('/', name - 1);
		if (parent == std::string::npos)
			continue;
		// (the folder it came from stays part of its name, so that it can be put back)
		const std::string base = folder + "/" + file.substr(parent + 1, name - parent - 1) + "_" + file.substr(name + 1);
		std::string to = base;
		struct stat info;
		for (int n = 1; lstat(to.c_str(), &info) == 0; n++)
			to = base + "." + std::to_string(n);
		if (rename(file.c_str(), to.c_str()) != 0) {
			error = file + " could not be moved: " + strerror(errno);
			return false;
		}
		moved++;
	}
	return true;
}

std::string CacheFolder()
{
	const char* home = getenv("HOME");
	std::string folder = home != nullptr ? home : "/tmp";
#if defined(__HAIKU__) || defined(__VOS__)
	folder += "/config";
	mkdir(folder.c_str(), 0700);		// (root has none until something makes it: the first start of a new system)
	folder += "/cache";
#else
	const char* cache = getenv("XDG_CACHE_HOME");
	if (cache != nullptr && cache[0] == '/')
		folder = cache;
	else
		folder += "/.cache";
#endif
	mkdir(folder.c_str(), 0700);
	folder += "/ablyss_package_manager";
	mkdir(folder.c_str(), 0700);
	return folder;
}

}	// namespace ablyss_package_manager
