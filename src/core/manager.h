// The manager without its window: the catalog, what is installed, what GitHub offers, and fetching it. Nothing here
// belongs to a toolkit; the calls block, so a window makes them from a thread of its own.
#pragma once

#include "platform.h"

#include <functional>
#include <string>
#include <vector>

namespace lhpm {

struct App {
	std::string id, name, description;	// (description: one line)
	std::string about;			// what it is and does, a few sentences
	std::string repo;			// "owner/repository"
	std::string package;		// its name on this system
};

struct Offer {
	std::string version;		// "version-release", as in the file's name
	std::string tag, page;
	std::string file, url;
	std::string sha256;			// as GitHub gives it
	long long size = 0;
	std::string notes;			// what changed: of every release newer than what is installed
};

enum class State {
	kUnknown,			// not looked yet, or looking failed
	kNoDownload,		// no release has a package for this system
	kNotInstalled,
	kUpdate,
	kCurrent,
	kNewer				// what is installed is newer than any release
};

struct Status {
	std::string installed;		// empty: not installed
	Offer offer;
	State state = State::kUnknown;
	std::string error;
};

// the catalog's apps that run on this system; false: error says why
bool ReadCatalog(const std::string& text, const Platform& platform, std::vector<App>& apps, std::string& error);

// The catalog from the manager's repository; failing that the copy of it that was fetched last, failing that the file
// that came with the program. warning is set when it is not today's from the repository.
bool LoadCatalog(const Platform& platform, const std::string& installedCopy, std::vector<App>& apps, std::string& warning,
	std::string& error);

// from a list of a repository's releases (GitHub's answer): what there is for this app
Status Judge(const std::string& releases, const App& app, const Platform& platform, const std::string& installed);

// Looks up what is installed and what is offered. An answer from GitHub is used again for half an hour unless fresh is set,
// and an old one stands in when GitHub cannot be asked (error then says so too).
Status Check(const App& app, const Platform& platform, bool fresh);

// Downloads the offer's package and compares its SHA-256. file is where it was put.
bool FetchPackage(const Offer& offer, const std::function<bool(long long, long long)>& progress, std::string& file,
	std::string& error);

}	// namespace lhpm
