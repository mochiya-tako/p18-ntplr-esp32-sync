#pragma once

#include <Arduino.h>
#include <esp_http_server.h>
#include <stdint.h>
#include <stdio.h>

namespace pj02 {
struct WebStatus {
  uint32_t ip = 0;
  uint32_t peer = 0;
  uint32_t upstream = 0;
  uint32_t requests = 0;
  uint32_t p18Requests = 0;
  uint32_t p18Replies = 0;
  int64_t uptimeSeconds = 0;
  int64_t lastAlignUs = 0;
  bool listening = false;
  bool p18Enabled = false;
  bool aligned = false;
  bool useUpstream = false;
  bool p18Ready = false;
  bool gnssReady = false;
  bool hasAlignSample = false;
};

class StatusWeb {
 public:
  void publish(const WebStatus& status) {
    portENTER_CRITICAL(&mux_);
    status_ = status;
    portEXIT_CRITICAL(&mux_);
  }

  bool start() {
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.lru_purge_enable = true;
    config.max_open_sockets = 3;
    config.recv_wait_timeout = 2;
    config.send_wait_timeout = 2;
    if (httpd_start(&server_, &config) != ESP_OK) return false;
    httpd_uri_t home{};
    home.uri = "/";
    home.method = HTTP_GET;
    home.handler = serve;
    home.user_ctx = this;
    if (httpd_register_uri_handler(server_, &home) == ESP_OK) return true;
    httpd_stop(server_);
    server_ = nullptr;
    return false;
  }

 private:
  WebStatus read() {
    portENTER_CRITICAL(&mux_);
    const auto copy = status_;
    portEXIT_CRITICAL(&mux_);
    return copy;
  }

  static esp_err_t serve(httpd_req_t* request) {
    const auto s = static_cast<StatusWeb*>(request->user_ctx)->read();
    char offset[48] = "未計測";
    if (s.hasAlignSample) {
      snprintf(offset, sizeof(offset), "%+.3f ms", double(s.lastAlignUs) / 1000.0);
    }
    const String ip = s.ip ? IPAddress(s.ip).toString() : "未取得";
    const String peer = s.peer ? IPAddress(s.peer).toString() : "未設定";
    const String upstream = s.upstream ? IPAddress(s.upstream).toString() : "未設定";

    // The HTTP server calls handlers serially on its own task.
    static char page[3072];
    const int size = snprintf(page, sizeof(page), R"HTML(<!doctype html>
<html lang="ja"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>PJ-02 NTPサーバー</title>
<style>body{font:16px system-ui,sans-serif;max-width:36rem;margin:2rem auto;padding:0 1rem;color:#16252d;background:#f4f7f9}h1{font-size:1.6rem}dl{background:white;border:1px solid #d8e2e7;border-radius:12px;padding:0 1rem}.row{display:flex;justify-content:space-between;gap:1rem;padding:.65rem 0;border-bottom:1px solid #e8eef1}.row:last-child{border-bottom:0}dd{margin:0;text-align:right;font-variant-numeric:tabular-nums}a{color:#125875}</style>
<h1>PJ-02 NTPサーバー</h1>
<p>%s · %s</p>
<dl>
<div class="row"><dt>AtomのIP</dt><dd>%s</dd></div>
<div class="row"><dt>GNSS/PPS</dt><dd>%s</dd></div>
<div class="row"><dt>P18</dt><dd>%s</dd></div>
<div class="row"><dt>P18向け時刻源</dt><dd>%s</dd></div>
<div class="row"><dt>P18向け同期状態</dt><dd>%s</dd></div>
<div class="row"><dt>全NTP要求</dt><dd>%lu</dd></div>
<div class="row"><dt>P18要求 / 応答</dt><dd>%lu / %lu</dd></div>
<div class="row"><dt>直近の正秒送信のずれ（Atom内）</dt><dd>%s</dd></div>
<div class="row"><dt>稼働時間</dt><dd>%lld 秒</dd></div>
</dl><p><a href="/">表示を更新</a></p></html>)HTML",
        s.listening ? "NTP待ち受け中" : "NTP待ち受けなし",
        !s.p18Enabled ? "P18専用応答無効" : (s.aligned ? "正秒応答" : "即時応答"),
        ip.c_str(), s.gnssReady ? "同期済み" : "未同期", peer.c_str(),
        !s.p18Enabled ? "無効" : (s.useUpstream ? upstream.c_str() : "GNSS/PPS"),
        !s.p18Enabled ? "無効" : (s.p18Ready ? "同期済み" : "未同期"),
        (unsigned long)s.requests, (unsigned long)s.p18Requests,
        (unsigned long)s.p18Replies, offset, (long long)s.uptimeSeconds);
    if (size < 0 || size >= int(sizeof(page))) {
      return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "Status unavailable");
    }
    httpd_resp_set_type(request, "text/html; charset=utf-8");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    return httpd_resp_send(request, page, size);
  }

  httpd_handle_t server_ = nullptr;
  portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
  WebStatus status_;
};
}
