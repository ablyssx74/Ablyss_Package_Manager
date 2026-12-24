#include "manager.h"

#include "json.h"
#include "net.h"
#include "version.h"

#include <sys/stat.h>

#include <cstdio>
#include <ctime>
#include <mutex>

namespace ablyss_package_manager {

// (a test build may point these elsewhere)
#ifdef ABLYSS_PACKAGE_MANAGER_TEST_API
static const char* const kApi = ABLYSS_PACKAGE_MANAGER_TEST_API "/repos/";
static const char* const kCatalogUrl = ABLYSS_PACKAGE_MANAGER_TEST_API "/catalog.json";
static const char* const kDownloads = ABLYSS_PACKAGE_MANAGER_TEST_API "/";
#else
static const char* const kApi = "https://api.github.com/repos/";
static const char* const kCatalogUrl
	= "https://raw.githubusercontent.com/ablyssx74/Ablyss_Package_Manager/main/catalog.json";
static const char* const kDownloads = "https://github.com/";
#endif
static const char* const kOwner = "ablyssx74/";

static bool ReadFile(const std::string& path, std::string& text)
{
	FILE* in = fopen(path.c_str(), "rb");
	if (in == nullptr)
		return false;
	text.clear();
	char buffer[65536];
	size_t got;
	while ((got = fread(buffer, 1, sizeof(buffer), in)) > 0)
		text.append(buffer, got);
	const bool ok = !ferror(in);
	fclose(in);
	return ok;
}

static void WriteFile(const std::string& path, const std::string& text)
{
	const std::string part = path + ".new";
	FILE* out = fopen(part.c_str(), "wb");
	if (out == nullptr)
		return;
	const bool ok = fwrite(text.data(), 1, text.size(), out) == text.size();
	if (fclose(out) == 0 && ok)
		rename(part.c_str(), path.c_str());
	else
		remove(part.c_str());
}

bool ReadCatalog(const std::string& text, const Platform& platform, std::vector<App>& apps, std::string& error)
{
	Json json;
	if (!Json::Parse(text, json) || !json["apps"].IsArray()) {
		error = "the list of apps cannot be read";
		return false;
	}
	if (json["format"].Number() != 1) {
		error = "the list of apps needs a newer version of this program";
		return false;
	}
	apps.clear();
	for (const Json& entry : json["apps"].Items()) {
		// (RenkuOS is Haiku to everything else; an app may have a build of its own for it, under "renku")
		const bool renku = platform.target == "haiku" && RenkuRevision() > 0 && entry["targets"]["renku"].IsObject();
		const Json& target = entry["targets"][renku ? "renku" : platform.target.c_str()];
		if (!target.IsObject())
			continue;
		if (target["arches"].IsArray()) {
			bool listed = false;
			for (const Json& arch : target["arches"].Items())
				listed = listed || arch.String() == platform.arch;
			if (!listed)
				continue;
		}
		// (an add-on a newer RenkuOS no longer needs: its kernel does the work, so it is not offered there)
		const int builtIn = (int)target["renku_builtin"].Number();
		if (builtIn > 0 && RenkuRevision() >= builtIn)
			continue;
		App app;
		app.id = entry["id"].String();
		app.name = entry["name"].String();
		app.description
			= target["description"].String().empty() ? entry["description"].String() : target["description"].String();
		// (a system may have words of its own for it)
		app.about = target["about"].String().empty() ? entry["about"].String() : target["about"].String();
		app.repo = entry["repo"].String();
		app.package = target["package"].String();
		app.prereleases = target["prereleases"].Bool();
		app.notes = target["notes"].String();
		app.noOpen = target["noopen"].Bool();
		app.unversioned = target["unversioned"].Bool();
		app.image = target["image"].String();
		app.home = target["home"].Bool();
		app.reboot = target["reboot"].Bool();
		if (target["releases"].IsArray()) {
			for (const Json& release : target["releases"].Items())
				app.releases.push_back(release.String());
		}
		if (target["needs"].IsArray()) {
			for (const Json& need : target["needs"].Items())
				app.needs.push_back(need.String());
		}
		// only the author's own repositories: the list cannot send the manager to anyone else's
		const std::string owner = kOwner;
		if (app.repo.compare(0, owner.size(), owner) != 0 || !IsPackageName(app.repo.substr(owner.size()))
			|| !IsPackageName(app.package) || !IsPackageName(app.id) || app.name.empty())
			continue;
		apps.push_back(app);
	}
	return true;
}

bool LoadCatalog(const Platform& platform, const std::string& installedCopy, std::vector<App>& apps, std::string& warning,
	std::string& error)
{
	const std::string kept = CacheFolder() + "/catalog.json";
	std::string text, why;
	warning.clear();
	if (Fetch(kCatalogUrl, text, why) && ReadCatalog(text, platform, apps, why)) {
		WriteFile(kept, text);
		return true;
	}
	warning = "The newest list of apps could not be fetched (" + why + ").";
	if (ReadFile(kept, text) && ReadCatalog(text, platform, apps, error))
		return true;
	if (ReadFile(installedCopy, text) && ReadCatalog(text, platform, apps, error))
		return true;
	error = warning;
	return false;
}

Status Judge(const std::string& releases, const App& app, const Platform& platform, const std::string& installed)
{
	Status status;
	status.installed = installed;
	Json json;
	if (!Json::Parse(releases, json) || !json.IsArray()) {
		status.error = "GitHub's answer cannot be read";
		return status;
	}

	struct Found {
		Offer offer;
		std::string body;
	};
	std::vector<Found> found;
	// whether the package without a release's tag is for this Debian release
	bool untaggedFits = app.releases.empty() || platform.release.empty();
	for (const std::string& release : app.releases)
		untaggedFits = untaggedFits || release == platform.release;
	bool othersOnly = false;	// there is a package, but for another release
	const std::string base = std::string(kDownloads) + app.repo + "/";
	for (const Json& release : json.Items()) {
		if (release["draft"].Bool() || (release["prerelease"].Bool() && !app.prereleases))
			continue;
		// (of one release's files, the one tagged for this Debian release goes before the untagged one)
		Found chosen;
		bool have = false, tagged = false;
		for (const Json& asset : release["assets"].Items()) {
			const std::string name = asset["name"].String();
			PackageFile file;
			// ("..._amd64.forky.deb" is read as the arch "amd64.forky"; a version of this program that knows of no
			// tags takes it for another processor's and leaves it alone)
			if (!ParsePackageFile(name, platform.suffix, file) || file.name != app.package)
				continue;
			std::string tag;
			const size_t dot = platform.suffix == ".deb" ? file.arch.find('.') : std::string::npos;
			if (dot != std::string::npos) {
				tag = file.arch.substr(dot + 1);
				file.arch.erase(dot);
			}
			if ((file.arch != platform.arch && file.arch != "any" && file.arch != "all") || !IsPackageName(name))
				continue;
			Found one;
			one.offer.version = file.version;
			one.offer.file = name;
			one.offer.url = asset["browser_download_url"].String();
			one.offer.size = static_cast<long long>(asset["size"].Number());
			const std::string digest = asset["digest"].String();
			if (digest.compare(0, 7, "sha256:") == 0)
				one.offer.sha256 = digest.substr(7);
			one.offer.tag = release["tag_name"].String();
			one.offer.page = release["html_url"].String();
			one.body = release["body"].String();
			// (a file is only taken from the release downloads of the app's own repository)
			if (one.offer.url.compare(0, base.size(), base) != 0)
				continue;
			if (tag.empty() ? !untaggedFits : tag != platform.release) {
				othersOnly = true;
				continue;
			}
			if (!have || (!tag.empty() && !tagged)) {
				chosen = one;
				have = true;
				tagged = !tag.empty();
			}
		}
		if (have)
			found.push_back(chosen);
	}
	if (found.empty()) {
		status.state = State::kNoDownload;
		if (othersOnly)
			status.error = "No package for Debian " + platform.release + " yet.";
		return status;
	}

	// the newest by version: releases need not have been made in order
	size_t best = 0;
	for (size_t i = 1; i < found.size(); i++) {
		if (CompareVersions(found[i].offer.version, found[best].offer.version) > 0)
			best = i;
	}
	status.offer = found[best].offer;

	if (installed.empty())
		status.state = State::kNotInstalled;
	else {
		// (an app whose installed version is not the release's, such as a driver that is named by NVIDIA's number while
		// the release is the setup program's, has nothing to compare: it is neither out of date nor newer)
		const int order = app.unversioned ? 0 : CompareVersions(status.offer.version, installed);
		status.state = order > 0 ? State::kUpdate : order < 0 ? State::kNewer : State::kCurrent;
	}

	// what changed: every version between the installed one and the one offered, newest first
	for (size_t i = 0; i < found.size() && app.notes.empty(); i++) {
		const Found& one = found[i];
		const bool between = status.state == State::kUpdate && CompareVersions(one.offer.version, installed) > 0;
		if (!between && one.offer.version != status.offer.version)
			continue;
		// (a file that did not change may be attached to release after release: its notes are those of the release that
		// brought it, the oldest that has it)
		bool older = false;
		for (size_t n = i + 1; n < found.size(); n++)
			older = older || CompareVersions(found[n].offer.version, one.offer.version) == 0;
		if (older)
			continue;
		if (!status.offer.notes.empty())
			status.offer.notes += "\n\n";
		status.offer.notes += one.offer.tag + "\n\n" + (one.body.empty() ? "(no notes with this release)" : one.body);
	}
	if (!app.notes.empty())
		status.offer.notes = app.notes;
	return status;
}

// GitHub gives a repository's releases a page at a time, newest first
static const size_t kPerPage = 50;
static const size_t kMostPages = 10;

// Releases of one repository may carry different programs, and those of one that is released often push another's out of
// the first page. So while nothing is found for the app, the next page is asked for and added to "releases" (and to the
// kept answer, for the next app of that repository). false: GitHub could not be asked, and why says why.
static bool LookFurtherBack(std::string& releases, const App& app, const Platform& platform, const std::string& installed,
	const std::string& kept, std::string& why)
{
	while (Judge(releases, app, platform, installed).state == State::kNoDownload) {
		Json json;
		if (!Json::Parse(releases, json) || !json.IsArray())
			return true;
		// (a page that was not full was the last one)
		const size_t count = json.Items().size();
		if (count == 0 || count % kPerPage != 0 || count / kPerPage >= kMostPages)
			return true;

		std::string page;
		if (!Fetch(kApi + app.repo + "/releases?per_page=" + std::to_string(kPerPage) + "&page="
				+ std::to_string(count / kPerPage + 1), page, why))
			return false;
		Json more;
		if (!Json::Parse(page, more) || !more.IsArray() || more.Items().empty())
			return true;
		// the two lists made one
		releases.erase(releases.find_last_of(']'));
		releases += "," + page.substr(page.find('[') + 1);
		WriteFile(kept, releases);
	}
	return true;
}

Status Check(const App& app, const Platform& platform, bool fresh)
{
	// several apps may live in one repository: one question serves them all
	static std::mutex lock;
	std::lock_guard<std::mutex> guard(lock);

	std::string name = app.repo;
	name[name.find('/')] = '_';
	const std::string kept = CacheFolder() + "/releases_" + name + ".json";

	std::string releases, error;
	struct stat info;
	const bool have = stat(kept.c_str(), &info) == 0;
	const time_t age = have ? time(nullptr) - info.st_mtime : 0;
	const bool recent = have && age >= 0 && age < (fresh ? 15 : 1800);
	if (!recent || !ReadFile(kept, releases)) {
		std::string why;
		if (Fetch(kApi + app.repo + "/releases?per_page=" + std::to_string(kPerPage), releases, why)) {
			WriteFile(kept, releases);
		} else {
			error = "Could not ask GitHub: " + why + ".";
			if (!ReadFile(kept, releases)) {
				Status status;
				status.installed = InstalledVersion(platform, app.package);
				status.error = error;
				return status;
			}
			error += " Showing the last answer.";
		}
	}
	const std::string installed = InstalledVersion(platform, app.package);
	std::string why;
	if (!LookFurtherBack(releases, app, platform, installed, kept, why) && error.empty())
		error = "Could not ask GitHub: " + why + ".";
	Status status = Judge(releases, app, platform, installed);
	// An app the system image has built in (Wine on the new V\OS) is no package, and is not found by name: it is there when
	// its file is. Which release it is cannot be told, so it is not offered again, only said to be there.
	struct stat inImage;
	if (installed.empty() && !app.image.empty() && app.image[0] == '/' && stat(app.image.c_str(), &inImage) == 0) {
		status.installed = "part of the system image";
		if (status.state == State::kNotInstalled || status.state == State::kUpdate)
			status.state = State::kCurrent;
	}
	if (status.error.empty())
		status.error = error;
	return status;
}

static bool AddNeeds(const std::vector<App>& apps, const std::vector<Status>& status, size_t index,
	std::vector<bool>& seen, std::vector<Needed>& needed, std::string& error)
{
	for (const std::string& id : apps[index].needs) {
		size_t i = 0;
		while (i < apps.size() && apps[i].id != id)
			i++;
		if (i == apps.size() || i >= status.size()) {
			error = apps[index].name + " needs \"" + id + "\", which is not in the list for this system.";
			return false;
		}
		if (seen[i])
			continue;
		seen[i] = true;
		if (!AddNeeds(apps, status, i, seen, needed, error))
			return false;
		if (status[i].state == State::kNotInstalled || status[i].state == State::kUpdate)
			needed.push_back({apps[i].name, status[i].offer});
		else if (status[i].installed.empty()) {
			error = apps[index].name + " needs " + apps[i].name + ", for which no download could be found.";
			return false;
		}
	}
	return true;
}

bool Needs(const std::vector<App>& apps, const std::vector<Status>& status, size_t index, std::vector<Needed>& needed,
	std::string& error)
{
	needed.clear();
	error.clear();
	if (index >= apps.size() || index >= status.size())
		return true;
	std::vector<bool> seen(apps.size(), false);
	seen[index] = true;
	return AddNeeds(apps, status, index, seen, needed, error);
}

bool FetchPackage(const Offer& offer, const std::function<bool(long long, long long)>& progress, std::string& file,
	std::string& error)
{
	if (offer.sha256.size() != 64) {
		error = "GitHub gives no SHA-256 for this file, so it cannot be checked. Nothing was installed.";
		return false;
	}
	if (!IsPackageName(offer.file)) {
		error = "the file has an unusable name";
		return false;
	}
	const std::string folder = CacheFolder() + "/packages";
	mkdir(folder.c_str(), 0700);
	file = folder + "/" + offer.file;
	if (Sha256(file) == offer.sha256)
		return true;		// (fetched before)
	if (!Download(offer.url, file, progress, error))
		return false;
	if (Sha256(file) != offer.sha256) {
		remove(file.c_str());
		error = "The downloaded file's SHA-256 does not match the one GitHub gives. It was thrown away.";
		return false;
	}
	return true;
}

}	// namespace ablyss_package_manager
