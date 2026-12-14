#include "version.h"

#include <cctype>

namespace ablyss_package_manager {

bool ParsePackageFile(const std::string& file, const std::string& suffix, PackageFile& result)
{
	if (file.size() <= suffix.size() || file.compare(file.size() - suffix.size(), suffix.size(), suffix) != 0)
		return false;
	const std::string stem = file.substr(0, file.size() - suffix.size());
	// Debian (Vitruvian): "<name>_<version>-<release>_<arch>.deb"
	if (suffix == ".deb") {
		const size_t first = stem.find('_');
		const size_t last = stem.rfind('_');
		if (first == std::string::npos || first == 0 || last <= first + 1 || last + 1 >= stem.size())
			return false;
		result.name = stem.substr(0, first);
		result.version = stem.substr(first + 1, last - first - 1);
		result.arch = stem.substr(last + 1);
		return true;
	}
	const size_t arch = stem.rfind('-');
	if (arch == std::string::npos || arch == 0)
		return false;
	const size_t release = stem.rfind('-', arch - 1);
	if (release == std::string::npos || release == 0)
		return false;
	const size_t version = stem.rfind('-', release - 1);
	if (version == std::string::npos || version == 0)
		return false;
	result.name = stem.substr(0, version);
	result.version = stem.substr(version + 1, arch - version - 1);
	result.arch = stem.substr(arch + 1);
	return true;
}

static bool Digit(char c) { return isdigit(static_cast<unsigned char>(c)) != 0; }
static bool Letter(char c) { return isalpha(static_cast<unsigned char>(c)) != 0; }

// one version number, without its release
static int CompareParts(const std::string& a, const std::string& b)
{
	size_t i = 0, j = 0;
	// (what is left of the longer one is judged with the dot in front of it still there: "1.0.r5" is newer than "1.0",
	// "1.0beta" is older)
	while (i < a.size() && j < b.size()) {
		while (i < a.size() && !Digit(a[i]) && !Letter(a[i]))
			i++;
		while (j < b.size() && !Digit(b[j]) && !Letter(b[j]))
			j++;
		if (i >= a.size() || j >= b.size())
			break;
		const bool numbers = Digit(a[i]);
		if (numbers != Digit(b[j]))
			return numbers ? 1 : -1;
		const size_t startA = i, startB = j;
		while (i < a.size() && (numbers ? Digit(a[i]) : Letter(a[i])))
			i++;
		while (j < b.size() && (numbers ? Digit(b[j]) : Letter(b[j])))
			j++;
		std::string x = a.substr(startA, i - startA), y = b.substr(startB, j - startB);
		if (numbers) {
			x.erase(0, x.find_first_not_of('0'));
			y.erase(0, y.find_first_not_of('0'));
			if (x.size() != y.size())
				return x.size() > y.size() ? 1 : -1;
		}
		const int order = x.compare(y);
		if (order != 0)
			return order > 0 ? 1 : -1;
	}
	const bool moreA = i < a.size(), moreB = j < b.size();
	if (!moreA && !moreB)
		return 0;
	// what is left over: more numbers make it newer, letters ("1.0beta") older
	if (moreA)
		return Letter(a[i]) ? -1 : 1;
	return Letter(b[j]) ? 1 : -1;
}

int CompareVersions(const std::string& a, const std::string& b)
{
	const size_t dashA = a.rfind('-'), dashB = b.rfind('-');
	const int order = CompareParts(a.substr(0, dashA), b.substr(0, dashB));
	if (order != 0 || dashA == std::string::npos || dashB == std::string::npos)
		return order;
	return CompareParts(a.substr(dashA + 1), b.substr(dashB + 1));
}

}	// namespace ablyss_package_manager
