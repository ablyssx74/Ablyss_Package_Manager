// Fetching from GitHub (libcurl) and checking what came.
#pragma once

#include <functional>
#include <string>

namespace ablyss_package_manager {

// once, before any of the rest, while there is only one thread
void NetInit();

// A page into memory. false: error says why.
bool Fetch(const std::string& url, std::string& body, std::string& error);

// A file onto disk. progress(received, total) may return false to give up; total is 0 while it is not known.
bool Download(const std::string& url, const std::string& file,
	const std::function<bool(long long, long long)>& progress, std::string& error);

// the file's SHA-256 in lower case hexadecimal, empty if it cannot be read
std::string Sha256(const std::string& file);

}	// namespace ablyss_package_manager
