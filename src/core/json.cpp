#include "json.h"

#include <cstdlib>
#include <cstring>

namespace ablyss_package_manager {

struct Json::Reader {
	const char* at;
	const char* end;

	void Space()
	{
		while (at < end && (*at == ' ' || *at == '\t' || *at == '\n' || *at == '\r'))
			at++;
	}

	bool Take(char c)
	{
		Space();
		if (at >= end || *at != c)
			return false;
		at++;
		return true;
	}

	bool Hex(unsigned& value)
	{
		if (end - at < 4)
			return false;
		value = 0;
		for (int i = 0; i < 4; i++) {
			const char c = *at++;
			value <<= 4;
			if (c >= '0' && c <= '9')
				value |= c - '0';
			else if (c >= 'a' && c <= 'f')
				value |= c - 'a' + 10;
			else if (c >= 'A' && c <= 'F')
				value |= c - 'A' + 10;
			else
				return false;
		}
		return true;
	}

	static void Utf8(std::string& to, unsigned c)
	{
		if (c < 0x80) {
			to += static_cast<char>(c);
		} else if (c < 0x800) {
			to += static_cast<char>(0xc0 | (c >> 6));
			to += static_cast<char>(0x80 | (c & 0x3f));
		} else if (c < 0x10000) {
			to += static_cast<char>(0xe0 | (c >> 12));
			to += static_cast<char>(0x80 | ((c >> 6) & 0x3f));
			to += static_cast<char>(0x80 | (c & 0x3f));
		} else {
			to += static_cast<char>(0xf0 | (c >> 18));
			to += static_cast<char>(0x80 | ((c >> 12) & 0x3f));
			to += static_cast<char>(0x80 | ((c >> 6) & 0x3f));
			to += static_cast<char>(0x80 | (c & 0x3f));
		}
	}

	bool Text(std::string& to)
	{
		if (!Take('"'))
			return false;
		while (at < end) {
			char c = *at++;
			if (c == '"')
				return true;
			if (c != '\\') {
				to += c;
				continue;
			}
			if (at >= end)
				return false;
			c = *at++;
			switch (c) {
				case '"': case '\\': case '/': to += c; break;
				case 'b': to += '\b'; break;
				case 'f': to += '\f'; break;
				case 'n': to += '\n'; break;
				case 'r': to += '\r'; break;
				case 't': to += '\t'; break;
				case 'u': {
					unsigned code;
					if (!Hex(code))
						return false;
					if (code >= 0xd800 && code < 0xdc00 && end - at >= 6 && at[0] == '\\' && at[1] == 'u') {
						at += 2;
						unsigned low;
						if (!Hex(low) || low < 0xdc00 || low > 0xdfff)
							return false;
						code = 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00);
					}
					Utf8(to, code);
					break;
				}
				default:
					return false;
			}
		}
		return false;
	}

	bool Word(const char* word)
	{
		const size_t length = strlen(word);
		if (static_cast<size_t>(end - at) < length || memcmp(at, word, length) != 0)
			return false;
		at += length;
		return true;
	}

	bool Value(Json& v, int depth)
	{
		if (depth > 32)
			return false;
		Space();
		if (at >= end)
			return false;
		if (*at == '"') {
			v.fType = kString;
			return Text(v.fString);
		}
		if (Take('{')) {
			v.fType = kObject;
			if (Take('}'))
				return true;
			do {
				std::string key;
				if (!Text(key) || !Take(':') || !Value(v.fMembers[key], depth + 1))
					return false;
			} while (Take(','));
			return Take('}');
		}
		if (Take('[')) {
			v.fType = kArray;
			if (Take(']'))
				return true;
			do {
				v.fItems.emplace_back();
				if (!Value(v.fItems.back(), depth + 1))
					return false;
			} while (Take(','));
			return Take(']');
		}
		if (Word("null"))
			return true;
		if (Word("true")) {
			v.fType = kBool;
			v.fNumber = 1;
			return true;
		}
		if (Word("false")) {
			v.fType = kBool;
			return true;
		}
		const char* start = at;
		while (at < end && *at != '\0' && strchr("+-0123456789.eE", *at) != nullptr)
			at++;
		if (at == start)
			return false;
		v.fType = kNumber;
		v.fNumber = strtod(std::string(start, at).c_str(), nullptr);
		return true;
	}
};

bool Json::Parse(const std::string& text, Json& result)
{
	Reader reader{text.data(), text.data() + text.size()};
	result = Json();
	if (!reader.Value(result, 0))
		return false;
	reader.Space();
	return reader.at == reader.end;
}

const Json& Json::operator[](const char* key) const
{
	static const Json none;
	const auto found = fMembers.find(key);
	return found == fMembers.end() ? none : found->second;
}

}	// namespace ablyss_package_manager
