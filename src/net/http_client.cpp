#include "net/http_client.hpp"
#include "app/platform.hpp"

#include <array>
#include <atomic>
#include <curl/curl.h>
#include <fstream>
#include <mutex>
#include <system_error>
#include <utility>

namespace wallpaper {

namespace {

// Contexto global de libcurl con caché compartida de DNS y sesiones TLS entre todos los hilos
class CurlGlobalContext {
public:
    static CurlGlobalContext& instance() {
        static CurlGlobalContext ctx;
        return ctx;
    }

    CURLSH* share_handle() const noexcept { return share_; }
    const std::string& ca_bundle() const noexcept { return ca_bundle_; }

private:
    CURLSH* share_{nullptr};
    std::array<std::mutex, CURL_LOCK_DATA_LAST> locks_{};
    std::string ca_bundle_;

    static void lock_cb(CURL* /*handle*/, curl_lock_data data, curl_lock_access /*access*/, void* userptr) {
        auto* self = static_cast<CurlGlobalContext*>(userptr);
        auto idx = static_cast<size_t>(data);
        if (self && idx < self->locks_.size()) {
            self->locks_[idx].lock();
        }
    }

    static void unlock_cb(CURL* /*handle*/, curl_lock_data data, void* userptr) {
        auto* self = static_cast<CurlGlobalContext*>(userptr);
        auto idx = static_cast<size_t>(data);
        if (self && idx < self->locks_.size()) {
            self->locks_[idx].unlock();
        }
    }

    CurlGlobalContext() {
        curl_global_init(CURL_GLOBAL_DEFAULT);
        ca_bundle_ = platform::detect_ca_bundle_path();

        share_ = curl_share_init();
        if (share_) {
            curl_share_setopt(share_, CURLSHOPT_USERDATA, this);
            curl_share_setopt(share_, CURLSHOPT_LOCKFUNC, &CurlGlobalContext::lock_cb);
            curl_share_setopt(share_, CURLSHOPT_UNLOCKFUNC, &CurlGlobalContext::unlock_cb);
            curl_share_setopt(share_, CURLSHOPT_SHARE, CURL_LOCK_DATA_DNS);
        }
    }

    ~CurlGlobalContext() {
        if (share_) {
            curl_share_cleanup(share_);
            share_ = nullptr;
        }
        curl_global_cleanup();
    }
};

struct TransferContext {
    const std::function<void(size_t, size_t)>* progress_cb{nullptr};
    const std::function<bool()>* cancel_cb{nullptr};
};

int curl_xferinfo_callback(void* clientp,
                           curl_off_t dltotal,
                           curl_off_t dlnow,
                           curl_off_t /*ultotal*/,
                           curl_off_t /*ulnow*/) {
    auto* ctx = static_cast<TransferContext*>(clientp);
    if (!ctx) return 0;

    if (ctx->cancel_cb && *(ctx->cancel_cb) && (*(ctx->cancel_cb))()) {
        return 1; // Abortar transferencia inmediatamente
    }

    if (ctx->progress_cb && *(ctx->progress_cb)) {
        (*(ctx->progress_cb))(
            dlnow > 0 ? static_cast<size_t>(dlnow) : 0,
            dltotal > 0 ? static_cast<size_t>(dltotal) : 0
        );
    }
    return 0;
}

size_t curl_string_write_callback(char* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* body = static_cast<std::string*>(userdata);
    size_t total_bytes = size * nmemb;
    body->append(ptr, total_bytes);
    return total_bytes;
}

size_t curl_file_write_callback(char* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* file = static_cast<std::ofstream*>(userdata);
    size_t total_bytes = size * nmemb;
    file->write(ptr, static_cast<std::streamsize>(total_bytes));
    return file->good() ? total_bytes : 0;
}

void apply_common_curl_opts(CURL* curl, const std::string& url, const std::string& user_agent, long connect_timeout_s) {
    auto& gctx = CurlGlobalContext::instance();
    if (gctx.share_handle()) {
        curl_easy_setopt(curl, CURLOPT_SHARE, gctx.share_handle());
    }
    if (!gctx.ca_bundle().empty()) {
        curl_easy_setopt(curl, CURLOPT_CAINFO, gctx.ca_bundle().c_str());
    }

    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT, user_agent.c_str());
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 10L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, connect_timeout_s);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);

    // Multiplexación HTTP/2 sobre TLS + compresión transparente (gzip/deflate/brotli/zstd) + TCP keep-alive
    curl_easy_setopt(curl, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_2TLS);
    curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(curl, CURLOPT_TCP_KEEPALIVE, 1L);
    curl_easy_setopt(curl, CURLOPT_TCP_KEEPIDLE, 30L);
    curl_easy_setopt(curl, CURLOPT_TCP_KEEPINTVL, 15L);
}

} // namespace

HttpClient::HttpClient() {
    (void)CurlGlobalContext::instance();
}

HttpClient::~HttpClient() {
    std::lock_guard<std::mutex> lock(pool_mutex_);
    for (void* h : handle_pool_) {
        if (h) {
            curl_easy_cleanup(static_cast<CURL*>(h));
        }
    }
    handle_pool_.clear();
}

HttpClient::HttpClient(HttpClient&& other) noexcept {
    std::lock_guard<std::mutex> lock(other.pool_mutex_);
    handle_pool_ = std::move(other.handle_pool_);
    user_agent_ = std::move(other.user_agent_);
    timeout_seconds_ = other.timeout_seconds_;
}

HttpClient& HttpClient::operator=(HttpClient&& other) noexcept {
    if (this != &other) {
        std::scoped_lock lock(pool_mutex_, other.pool_mutex_);
        for (void* h : handle_pool_) {
            if (h) curl_easy_cleanup(static_cast<CURL*>(h));
        }
        handle_pool_ = std::move(other.handle_pool_);
        user_agent_ = std::move(other.user_agent_);
        timeout_seconds_ = other.timeout_seconds_;
    }
    return *this;
}

void* HttpClient::borrow_handle() {
    void* handle = nullptr;
    {
        std::lock_guard<std::mutex> lock(pool_mutex_);
        if (!handle_pool_.empty()) {
            handle = handle_pool_.back();
            handle_pool_.pop_back();
        }
    }
    if (!handle) {
        handle = curl_easy_init();
    } else {
        // curl_easy_reset conserva conexiones vivas HTTP/2, caché DNS y sesiones TLS en este handle
        curl_easy_reset(static_cast<CURL*>(handle));
    }
    return handle;
}

void HttpClient::return_handle(void* handle) {
    if (!handle) return;
    std::lock_guard<std::mutex> lock(pool_mutex_);
    if (handle_pool_.size() < 8) {
        handle_pool_.push_back(handle);
    } else {
        curl_easy_cleanup(static_cast<CURL*>(handle));
    }
}

void HttpClient::set_timeout(long seconds) {
    timeout_seconds_ = seconds;
}

long HttpClient::get_timeout() const {
    return timeout_seconds_;
}

void HttpClient::set_user_agent(const std::string& user_agent) {
    user_agent_ = user_agent;
}

const std::string& HttpClient::get_user_agent() const {
    return user_agent_;
}

std::string HttpClient::url_encode(std::string_view value) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(value.size() + 16);

    for (unsigned char c : value) {
        const bool unreserved =
            (c >= 'A' && c <= 'Z') ||
            (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~';
        if (unreserved) {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(kHex[(c >> 4) & 0x0F]);
            out.push_back(kHex[c & 0x0F]);
        }
    }
    return out;
}

HttpResponse HttpClient::get(const std::string& url,
                             const std::map<std::string, std::string>& headers,
                             std::function<bool()> cancel_cb) {
    HttpResponse response;

    struct ScopedHandle {
        HttpClient* self;
        CURL* handle;
        ~ScopedHandle() { if (handle) self->return_handle(handle); }
    };

    ScopedHandle guard{this, static_cast<CURL*>(borrow_handle())};
    CURL* curl = guard.handle;
    if (!curl) {
        response.error = "No se pudo inicializar el manejador de libcurl";
        response.success = false;
        return response;
    }

    struct curl_slist* header_list = nullptr;
    for (const auto& [header_name, header_value] : headers) {
        std::string line = header_name + ": " + header_value;
        header_list = curl_slist_append(header_list, line.c_str());
    }

    char errbuf[CURL_ERROR_SIZE] = {0};
    std::string response_body;
    response_body.reserve(16 * 1024);

    apply_common_curl_opts(curl, url, user_agent_, timeout_seconds_);
    if (header_list) {
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, header_list);
    }
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, timeout_seconds_ * 3);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errbuf);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curl_string_write_callback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response_body);

    TransferContext xfer_ctx;
    if (cancel_cb) {
        xfer_ctx.cancel_cb = &cancel_cb;
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, curl_xferinfo_callback);
        curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &xfer_ctx);
    } else {
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 1L);
    }

    CURLcode res = curl_easy_perform(curl);
    if (res != CURLE_OK) {
        response.error = (errbuf[0] != '\0') ? errbuf : curl_easy_strerror(res);
        response.success = false;
    } else {
        long status_code = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status_code);
        response.status_code = static_cast<int>(status_code);
        response.body = std::move(response_body);
        response.success = (response.status_code >= 200 && response.status_code < 300);
        if (!response.success && response.error.empty()) {
            response.error = "Error HTTP " + std::to_string(response.status_code);
        }
    }

    if (header_list) {
        curl_slist_free_all(header_list);
    }

    return response;
}

bool HttpClient::download_file(const std::string& url,
                               const std::filesystem::path& destination,
                               std::function<void(size_t, size_t)> progress_cb,
                               std::function<bool()> cancel_cb) {
    std::error_code ec;
    if (destination.has_parent_path()) {
        std::filesystem::create_directories(destination.parent_path(), ec);
        if (ec) {
            return false;
        }
    }

    static std::atomic<uint64_t> temp_seq{0};
    std::filesystem::path temp_destination = destination;
    temp_destination += ".part." + std::to_string(temp_seq.fetch_add(1, std::memory_order_relaxed) + 1);

    std::ofstream out_file(temp_destination, std::ios::binary | std::ios::trunc);
    if (!out_file.is_open()) {
        return false;
    }

    struct ScopedHandle {
        HttpClient* self;
        CURL* handle;
        ~ScopedHandle() { if (handle) self->return_handle(handle); }
    };

    ScopedHandle guard{this, static_cast<CURL*>(borrow_handle())};
    CURL* curl = guard.handle;
    if (!curl) {
        out_file.close();
        std::filesystem::remove(temp_destination, ec);
        return false;
    }

    char errbuf[CURL_ERROR_SIZE] = {0};

    apply_common_curl_opts(curl, url, user_agent_, timeout_seconds_);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1024L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 30L);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errbuf);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curl_file_write_callback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &out_file);

    TransferContext xfer_ctx;
    if (progress_cb || cancel_cb) {
        xfer_ctx.progress_cb = progress_cb ? &progress_cb : nullptr;
        xfer_ctx.cancel_cb = cancel_cb ? &cancel_cb : nullptr;
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, curl_xferinfo_callback);
        curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &xfer_ctx);
    } else {
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 1L);
    }

    CURLcode res = curl_easy_perform(curl);
    long status_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status_code);

    out_file.close();

    bool success = (res == CURLE_OK) && (status_code >= 200 && status_code < 300);
    if (success) {
        std::filesystem::rename(temp_destination, destination, ec);
        if (ec) {
            std::filesystem::copy_file(temp_destination, destination,
                                       std::filesystem::copy_options::overwrite_existing, ec);
            std::filesystem::remove(temp_destination, ec);
        }
        return !ec;
    } else {
        std::filesystem::remove(temp_destination, ec);
        return false;
    }
}

} // namespace wallpaper
