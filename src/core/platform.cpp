#include "platform.h"

#include "version.h"

#include <sys/stat.h>
#include <sys/types.h>

#include <dirent.h>
#include <strings.h>

#include <cctype>
#include <cstdio>
#include <cstdlib>

namespace lhpm {

Platform CurrentPlatform()
{
#if defined(__HAIKU__)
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

std::string InstalledVersion(const Platform& platform, const std::string& package)
{
	if (!IsPackageName(package))
		return "";
	std::string best;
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

std::vector<std::string> InstallCommand(const Platform& platform, const std::vector<std::string>& files)
{
	std::vector<std::string> command;
#ifdef LHPM_TEST_INSTALL
	(void)platform;
	command = {LHPM_TEST_INSTALL};
#else
	if (platform.target == "haiku")
		command = {"/bin/pkgman", "install", "-y"};
	else
		command = {"pkexec", "pacman", "-U", "--noconfirm", "--"};
#endif
	command.insert(command.end(), files.begin(), files.end());
	return command;
}

std::string CacheFolder()
{
	const char* home = getenv("HOME");
	std::string folder = home != nullptr ? home : "/tmp";
#ifdef __HAIKU__
	folder += "/config/cache";
#else
	const char* cache = getenv("XDG_CACHE_HOME");
	if (cache != nullptr && cache[0] == '/')
		folder = cache;
	else
		folder += "/.cache";
#endif
	mkdir(folder.c_str(), 0700);
	folder += "/lhpm";
	mkdir(folder.c_str(), 0700);
	return folder;
}

}	// namespace lhpm
