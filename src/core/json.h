// A small JSON reader: all the manager needs for its catalog and GitHub's answers. No writer, no outside library, so the
// same code builds on Linux and on Haiku.
#pragma once

#include <map>
#include <string>
#include <vector>

namespace ablyss_package_manager {

class Json {
public:
	enum Type { kNull, kBool, kNumber, kString, kArray, kObject };

	// false: not JSON (or nested deeper than any answer we expect)
	static bool Parse(const std::string& text, Json& result);

	Type GetType() const { return fType; }
	bool IsObject() const { return fType == kObject; }
	bool IsArray() const { return fType == kArray; }

	// (anything missing or of another type reads as empty, so that answers need no checking at every step)
	const Json& operator[](const char* key) const;
	const std::vector<Json>& Items() const { return fItems; }
	std::string String() const { return fType == kString ? fString : std::string(); }
	double Number() const { return fType == kNumber ? fNumber : 0; }
	bool Bool() const { return fType == kBool && fNumber != 0; }

private:
	struct Reader;

	Type fType = kNull;
	double fNumber = 0;
	std::string fString;
	std::vector<Json> fItems;
	std::map<std::string, Json> fMembers;
};

}	// namespace ablyss_package_manager
