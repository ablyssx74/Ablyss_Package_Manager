// The manager without its window: the catalog, what is installed, what GitHub offers, and fetching it. Nothing here
// belongs to a toolkit; the calls block, so a window makes them from a thread of its own.
#pragma once

#include "platform.h"

#include <functional>
#include <string>
#include <vector>

namespace ablyss_package_manager {

struct App {
	std::string id, name, description;	// (description: one line)
	std::string about;			// what it is and does, a few sentences
	std::string repo;			// "owner/repository"
	std::string package;		// its name on this system
	std::string notes;			// said in place of release notes: the releases it comes with are another program's
	bool noOpen = false;		// nothing of it is meant to be opened from here
	bool unversioned = false;	// what is installed has a version of its own (a driver's), not the release's: never compared
	std::string image;			// a file the system image itself comes with, when it has this app built in (not a package)
	// the Debian releases its untagged package is built for (empty: any of them). A file tagged for a release,
	// "..._amd64.forky.deb", is for that one only.
	std::vector<std::string> releases;
	std::vector<std::string> needs;	// ids of apps in the list whose packages this one needs
	bool prereleases = false;	// releases marked as pre-releases count too
	bool home = false;			// installed for this user only (Haiku: pkgman --home)
	bool reboot = false;		// takes effect after the computer is restarted (a kernel add-on)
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

// What has to be installed along with an app: the apps it needs, and what those need, that are missing or older than
// their release; each comes before whatever needs it. status has one entry for each of apps. false: one that is missing
// cannot be had, and error says which.
struct Needed {
	std::string name;
	Offer offer;
};
bool Needs(const std::vector<App>& apps, const std::vector<Status>& status, size_t index, std::vector<Needed>& needed,
	std::string& error);

// Downloads the offer's package and compares its SHA-256. file is where it was put.
bool FetchPackage(const Offer& offer, const std::function<bool(long long, long long)>& progress, std::string& file,
	std::string& error);

}	// namespace ablyss_package_manager
