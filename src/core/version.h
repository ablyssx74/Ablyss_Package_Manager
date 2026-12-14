// Package file names and the order of version numbers.
#pragma once

#include <string>

namespace ablyss_package_manager {

struct PackageFile {
	std::string name;		// "cricket"
	std::string version;	// "0.0.92-1" (version and release)
	std::string arch;		// "x86_64"
};

// "<name>-<version>-<release>-<arch><suffix>", as pacman and Haiku name their packages; with ".deb" as the suffix,
// "<name>_<version>-<release>_<arch>.deb"
bool ParsePackageFile(const std::string& file, const std::string& suffix, PackageFile& result);

// below, equal to or above zero as a is older than, the same as or newer than b: numbers count as numbers, and a number is
// newer than letters (the way pacman orders them)
int CompareVersions(const std::string& a, const std::string& b);

}	// namespace ablyss_package_manager
