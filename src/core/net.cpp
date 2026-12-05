#include "net.h"

#include <curl/curl.h>
#include <openssl/evp.h>

#include <cstdio>

namespace ablyss_package_manager {

void NetInit()
{
	curl_global_init(CURL_GLOBAL_DEFAULT);
}

namespace {

struct Transfer {
	std::string* body = nullptr;
	FILE* file = nullptr;
	const std::function<bool(long long, long long)>* progress = nullptr;
};

size_t Write(char* data, size_t size, size_t count, void* user)
{
	Transfer& to = *static_cast<Transfer*>(user);
	const size_t bytes = size * count;
	if (to.file != nullptr)
		return fwrite(data, 1, bytes, to.file);
	if (to.body->size() + bytes > 16 * 1024 * 1024)
		return 0;		// (no answer we ask for is anywhere near this)
	to.body->append(data, bytes);
	return bytes;
}

int Progress(void* user, curl_off_t total, curl_off_t now, curl_off_t, curl_off_t)
{
	const Transfer& to = *static_cast<Transfer*>(user);
	return to.progress != nullptr && !(*to.progress)(now, total) ? 1 : 0;
}

bool Perform(const std::string& url, Transfer& transfer, std::string& error)
{
	CURL* curl = curl_easy_init();
	if (curl == nullptr) {
		error = "the network library did not start";
		return false;
	}
	char detail[CURL_ERROR_SIZE] = "";
	curl_slist* headers = curl_slist_append(nullptr, "Accept: application/vnd.github+json, */*");
	curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
	curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
	curl_easy_setopt(curl, CURLOPT_USERAGENT, "ablyss_package_manager");
	curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
	curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 8L);
#ifndef ABLYSS_PACKAGE_MANAGER_TEST_API
	curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
	curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "https");
#endif
	curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 20L);
	curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 100L);
	curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 60L);
	curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, detail);
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, Write);
	curl_easy_setopt(curl, CURLOPT_WRITEDATA, &transfer);
	curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, Progress);
	curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &transfer);
	curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);

	const CURLcode result = curl_easy_perform(curl);
	long status = 0;
	curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
	curl_slist_free_all(headers);
	curl_easy_cleanup(curl);

	if (result == CURLE_ABORTED_BY_CALLBACK) {
		error = "stopped";
		return false;
	}
	if (result != CURLE_OK) {
		error = detail[0] != '\0' ? detail : curl_easy_strerror(result);
		return false;
	}
	if (status != 200) {
		if (status == 403 || status == 429)
			error = "GitHub is not answering more questions from this address for now (try again within the hour)";
		else
			error = "the server answered " + std::to_string(status);
		return false;
	}
	return true;
}

}	// namespace

bool Fetch(const std::string& url, std::string& body, std::string& error)
{
	body.clear();
	Transfer transfer;
	transfer.body = &body;
	return Perform(url, transfer, error);
}

bool Download(const std::string& url, const std::string& file,
	const std::function<bool(long long, long long)>& progress, std::string& error)
{
	Transfer transfer;
	transfer.file = fopen(file.c_str(), "wb");
	transfer.progress = &progress;
	if (transfer.file == nullptr) {
		error = "cannot write " + file;
		return false;
	}
	bool ok = Perform(url, transfer, error);
	if (fclose(transfer.file) != 0 && ok) {
		error = "cannot write " + file;
		ok = false;
	}
	if (!ok)
		remove(file.c_str());
	return ok;
}

std::string Sha256(const std::string& file)
{
	FILE* in = fopen(file.c_str(), "rb");
	if (in == nullptr)
		return "";
	EVP_MD_CTX* context = EVP_MD_CTX_new();
	bool ok = context != nullptr && EVP_DigestInit_ex(context, EVP_sha256(), nullptr) == 1;
	char buffer[65536];
	size_t got;
	while (ok && (got = fread(buffer, 1, sizeof(buffer), in)) > 0)
		ok = EVP_DigestUpdate(context, buffer, got) == 1;
	ok = ok && !ferror(in);
	unsigned char digest[EVP_MAX_MD_SIZE];
	unsigned length = 0;
	ok = ok && EVP_DigestFinal_ex(context, digest, &length) == 1;
	EVP_MD_CTX_free(context);
	fclose(in);
	std::string text;
	for (unsigned i = 0; ok && i < length; i++) {
		char pair[3];
		snprintf(pair, sizeof(pair), "%02x", digest[i]);
		text += pair;
	}
	return text;
}

}	// namespace ablyss_package_manager
