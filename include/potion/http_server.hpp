#pragma once
#include "kindle_display.hpp"
#include "potion/app_state.hpp"
#include "potion/image_cache.hpp"
#include "potion/markdown.hpp"
#include "potion/notion_client.hpp"
#include "potion/page_cache.hpp"
#include "potion/reading_positions.hpp"
#include "potion/update_checker.hpp"
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>
namespace potion {
enum class CachePolicy {
  no_store,
  proxied_image,
  immutable_asset
};
const char *cache_control_value(CachePolicy policy) noexcept;
bool is_immutable_asset_path(const std::string &relative_path) noexcept;

struct ServerOptions {
  std::string data_dir{"/var/local/potion"};
  std::string asset_dir{"assets"};
  std::string simulator_asset_dir{"simulator"};
  std::string token_import_path;
  std::string ca_bundle_path;
  std::string image_cache_dir{"/tmp/potion_cache"};
  std::string page_cache_dir{"/tmp/potion_cache"};
  std::string start_page_id;
  std::uint16_t port{8766};
  std::uint16_t remote_setup_port{8767};
  bool simulator{};
  std::string display_journal{"/var/local/kindledev-night-mode.restore"};
  std::shared_ptr<kindle_display::Device> display_device;
  bool update_checks_enabled{};
  std::size_t worker_count{4};
  std::size_t image_cache_max_bytes{32 * 1024 * 1024};
  std::size_t image_cache_max_entries{128};
  std::function<bool(const std::string &, std::string &)> token_validator;
  std::function<bool(const std::string &, const std::string &, PageDocument &,
                     std::string &)> page_retriever;
  std::function<std::vector<PageSummary>(const std::string &,
                                         const std::string &,
                                         std::string &)> page_searcher;
  std::function<bool(const std::string &, const std::string &, BinaryResponse &,
                     std::string &)> html_embed_retriever;
  ImageDownloadFunction image_downloader;
  ImageRefreshFunction image_refresher;
  UpdatePostFunction update_poster;
  DeviceTelemetryFunction device_telemetry;
};
class HttpServer {
public:
  explicit HttpServer(ServerOptions options);
  ~HttpServer();
  int run();
  void stop() noexcept;
  static void request_stop() noexcept;
  std::uint16_t bound_port() const noexcept { return bound_port_.load(); }
private:
  struct PendingClient {
    int fd{-1};
    bool remote_setup{};
  };
  void handle_client(int client) noexcept;
  void handle_remote_setup_client(int client) noexcept;
  void worker_loop() noexcept;
  void image_prefetch_loop() noexcept;
  void schedule_image_prefetch(const std::vector<std::string> &keys);
  void clear_image_prefetch() noexcept;
  bool retrieve_image(const std::string &key, BinaryResponse &image,
                      std::string &error);
  void wake_listener() noexcept;
  bool validate_token(const std::string &token, std::string &error);
  std::string remote_setup_url() const;
  std::string remote_setup_path() const;
  void publish_remote_setup(std::string path, std::string url);
  void clear_remote_setup();
  std::string effective_settings_json();
  std::string set_night_mode(const std::string &value, bool &ok);
  ServerOptions options_;
  kindle_display::Controller display_;
  std::mutex display_settings_mutex_;
  AppState state_;
  ReadingPositionStore positions_;
  NotionClient notion_;
  UpdateChecker update_checker_;
  ImageRegistry images_;
  SessionImageCache image_cache_;
  SessionPageCache page_cache_;
  MarkdownRenderer renderer_;
  std::string token_import_message_;
  std::atomic<bool> stopping_{false};
  std::atomic<std::uint16_t> bound_port_{0};
  std::mutex clients_mutex_;
  std::set<int> active_clients_;
  std::mutex pending_mutex_;
  std::condition_variable pending_condition_;
  std::deque<PendingClient> pending_clients_;
  std::vector<std::thread> workers_;
  std::mutex image_prefetch_mutex_;
  std::condition_variable image_prefetch_condition_;
  std::deque<std::string> image_prefetch_queue_;
  std::set<std::string> image_prefetch_queued_;
  std::string image_prefetch_active_;
  std::thread image_prefetch_worker_;
  mutable std::mutex remote_setup_mutex_;
  std::string remote_setup_path_;
  std::string remote_setup_url_;
  int wake_read_{-1}, wake_write_{-1};
};
}
