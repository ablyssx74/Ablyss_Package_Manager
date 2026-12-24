// What differs between the systems the manager runs on, apart from the window.
#pragma once

#include <string>
#include <vector>

namespace ablyss_package_manager {

struct Platform {
	std::string target;		// the catalog's name for this system: "arch", "haiku" or "vitruvian"
	std::string arch;		// the architecture in package file names: "x86_64", "x86_gcc2", ...
	std::string suffix;		// what a package file ends with
	std::string title;		// for people
	std::string release = {};	// Vitruvian: the Debian release's codename, "trixie" or "forky" (empty: unknown, or another system)
};

// the system this build is for
Platform CurrentPlatform();

// A package name that is safe to hand to other programs
bool IsPackageName(const std::string& name);

// Whether this is the stateless V\OS, where apps are bundles added with vos-bundle (the old one uses apt).
bool StatelessSystem();

// The installed version ("version-release") of a package, empty if it is not installed
std::string InstalledVersion(const Platform& platform, const std::string& package);

// The command that installs downloaded package files together (asks for permission by itself where one is needed)
std::vector<std::string> InstallCommand(const Platform& platform, const std::vector<std::string>& files, bool ask = false,
	bool home = false);
// (with ask set, on Haiku: only what it would install is told, and pkgman is to be answered "no")
// (with home set, on Haiku: for this user only, pkgman --home)

// Vitruvian: what installing package files would do besides installing them, read from a simulation (which needs no
// rights). apt fetches whatever a package depends on, a newer system too, and with -y it asks about none of it.
struct InstallPlan {
	std::string systemFrom, systemTo;		// vos would be upgraded from one version to the other (both empty: it would not)
	std::vector<std::string> removed;		// installed packages that would go: "name [version]"
};
std::vector<std::string> SimulateCommand(const std::vector<std::string>& files);
InstallPlan ReadInstallPlan(const std::string& output);

// RenkuOS: the revision after the "+" in the kernel's version (hrev60072+1418 is 1418). 0 on any other system.
int RenkuRevision();

// Haiku: when pkgman finds a package it is to download lying in a folder of an earlier change to the system, without the
// mark of a finished download, it tries to resume it; for a file that is in fact whole the server refuses, and the
// installation fails. These are such files, among those of the packages the plan says are to come from a repository.
std::vector<std::string> Leftovers(const std::string& plan);

// Moves them into a folder in the home folder. Nothing is deleted. moved counts those that were.
bool SetAside(const std::vector<std::string>& files, size_t& moved, std::string& folder, std::string& error);

// The name an installed package goes by on this system, and whether it is installed for this user only (Haiku's home).
// false: not installed.
bool InstalledAs(const Platform& platform, const std::string& package, std::string& name, bool& home);

// What opens an installed package: on Haiku the program (its entry in the Deskbar's menu, or its file in apps), on
// Linux its .desktop file. Empty if the package has nothing to open.
std::string LaunchTarget(const Platform& platform, const std::string& package);

// The command that removes an installed package. With ask set it only tells what it would remove: on Haiku pkgman is
// then to be answered "no", on Linux it lists the names.
std::vector<std::string> RemoveCommand(const Platform& platform, const std::string& name, bool home, bool ask);

// Where downloads and GitHub's answers are kept (made if it is not there)
std::string CacheFolder();

}	// namespace ablyss_package_manager
