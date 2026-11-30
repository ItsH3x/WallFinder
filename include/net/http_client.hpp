#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>

namespace wallpaper {

struct HttpResponse {
    int status_code = 0;
    std::string body;
    std::string error;
    bool success = false;
};

class HttpClient {
public:
    HttpClient();
    ~HttpClient();

    HttpClient(const HttpClient&) = delete;
    HttpClient& operator=(const HttpClient&) = delete;
    HttpClient(HttpClient&& other) noexcept;
    HttpClient& operator=(HttpClient&& other) noexcept;

    HttpResponse get(const std::string& url,
                     const std::map<std::string, std::string>& headers = {},
                     std::function<bool()> cancel_cb = nullptr);

    bool download_file(const std::string& url,
                       const std::filesystem::path& destination,
                       std::function<void(size_t downloaded, size_t total)> progress_cb = nullptr,
                       std::function<bool()> cancel_cb = nullptr);

    // Codificación RFC 3986 en C++ puro sin coste de inicialización de libcurl
    static std::string url_encode(std::string_view value);

    void set_timeout(long seconds);
    [[nodiscard]] long get_timeout() const;

    void set_user_agent(const std::string& user_agent);
    [[nodiscard]] const std::string& get_user_agent() const;

private:
    void* curl_handle_{nullptr}; // Handle persistente para reutilizar conexiones TCP/TLS y multiplexación HTTP/2
    std::string user_agent_{"WallpaperFinder/1.0"};
    long timeout_seconds_{10};

    void* acquire_reset_handle();
};

} // namespace wallpaper
