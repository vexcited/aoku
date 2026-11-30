#include "websocket.h"

#include <CommonCrypto/CommonDigest.h>
#include <curl/curl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

// .NET sends an empty pong that often, whatever else is sent.
static constexpr uint64_t KEEP_ALIVE = 30000;
// milliseconds a frame may take to leave, and a close to be answered.
static constexpr uint64_t SENDING = 15000;
static constexpr uint32_t CLOSING = 1000;
// no message is taken over that many bytes.
static constexpr size_t MOST = 16u << 20;

static const char GUID[] = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";

enum {
  OP_MORE = 0x0,
  OP_TEXT = 0x1,
  OP_BINARY = 0x2,
  OP_CLOSE = 0x8,
  OP_PING = 0x9,
  OP_PONG = 0xa,
};

typedef struct {
  uint8_t *bytes;
  size_t size, room;
} buffer;

struct websocket {
  CURL *curl;
  curl_socket_t fd;
  // what came and is not read yet, and the message being put together.
  buffer in, message;
  uint8_t opcode;
  // when it was last kept alive.
  uint64_t kept;
  // a close was sent, and the socket is over.
  bool closing, closed;
};

static uint64_t now_ms(void) {
  return clock_gettime_nsec_np(CLOCK_MONOTONIC) / 1000000;
}

static bool grow(buffer *b, const void *bytes, size_t length) {
  if (b->size + length > b->room) {
    size_t room = b->room ? b->room : 4096;

    while (room < b->size + length) {
      room *= 2;
    }

    uint8_t *grown = realloc(b->bytes, room);

    if (!grown) {
      return false;
    }

    b->bytes = grown;
    b->room = room;
  }

  if (length) {
    memcpy(b->bytes + b->size, bytes, length);
  }

  b->size += length;
  return true;
}

static void base64(const uint8_t *bytes, size_t length, char *out) {
  static const char DIGITS[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  size_t n = 0;

  for (size_t i = 0; i < length; i += 3) {
    uint32_t three = (uint32_t)bytes[i] << 16;

    three |= i + 1 < length ? (uint32_t)bytes[i + 1] << 8 : 0;
    three |= i + 2 < length ? bytes[i + 2] : 0;
    out[n++] = DIGITS[three >> 18];
    out[n++] = DIGITS[(three >> 12) & 63];
    out[n++] = i + 1 < length ? DIGITS[(three >> 6) & 63] : '=';
    out[n++] = i + 2 < length ? DIGITS[three & 63] : '=';
  }

  out[n] = 0;
}

static bool ready(const websocket *w, bool to_read, uint64_t ms) {
  struct pollfd fd = {.fd = w->fd, .events = to_read ? POLLIN : POLLOUT};

  return poll(&fd, 1, (int)(ms > 60000 ? 60000 : ms)) > 0;
}

static bool send_all(websocket *w, const uint8_t *bytes, size_t length) {
  uint64_t until = now_ms() + SENDING;

  while (length) {
    size_t sent = 0;
    CURLcode code = curl_easy_send(w->curl, bytes, length, &sent);

    if (code == CURLE_AGAIN) {
      uint64_t now = now_ms();

      if (now >= until) {
        return false;
      }

      ready(w, false, until - now);
      continue;
    }

    if (code != CURLE_OK) {
      return false;
    }

    bytes += sent;
    length -= sent;
  }

  return true;
}

// what came is added to what is not read yet, waiting up to `ms` for it.
// 1 when some did, 0 when none did, -1 when none will.
static int receive(websocket *w, uint64_t ms) {
  uint8_t room[16384];

  for (int tried = 0; tried < 2; tried++) {
    size_t got = 0;
    CURLcode code = curl_easy_recv(w->curl, room, sizeof room, &got);

    if (code == CURLE_OK) {
      return got && grow(&w->in, room, got) ? 1 : -1;
    }

    // what tls holds is read before the socket is waited on.
    if (code != CURLE_AGAIN) {
      return -1;
    }

    if (tried || !ready(w, true, ms)) {
      break;
    }
  }

  return 0;
}

// every frame of a client is masked, and whole.
static bool frame(websocket *w, uint8_t opcode, const void *bytes,
                  size_t length) {
  uint8_t head[14];
  size_t n = 0;

  head[n++] = 0x80 | opcode;

  if (length < 126) {
    head[n++] = 0x80 | (uint8_t)length;
  }
  else if (length < 65536) {
    head[n++] = 0x80 | 126;
    head[n++] = (uint8_t)(length >> 8);
    head[n++] = (uint8_t)length;
  }
  else {
    head[n++] = 0x80 | 127;

    for (int shift = 56; shift >= 0; shift -= 8) {
      head[n++] = (uint8_t)((uint64_t)length >> shift);
    }
  }

  uint8_t *mask = head + n;

  arc4random_buf(mask, 4);
  n += 4;

  uint8_t *out = malloc(n + length);

  if (!out) {
    return false;
  }

  memcpy(out, head, n);

  for (size_t i = 0; i < length; i++) {
    out[n + i] = ((const uint8_t *)bytes)[i] ^ mask[i & 3];
  }

  bool sent = send_all(w, out, n + length);

  free(out);
  return sent;
}

static void destroy(websocket *w) {
  if (w->curl) {
    curl_easy_cleanup(w->curl);
  }

  free(w->in.bytes);
  free(w->message.bytes);
  free(w);
}

// the value of the header `name` of an answer, nullptr without it.
static const char *header_of(const char *answer, const char *name,
                             size_t *length) {
  size_t named = strlen(name);

  for (const char *line = strstr(answer, "\r\n"); line;
       line = strstr(line, "\r\n")) {
    line += 2;

    if (strncasecmp(line, name, named) || line[named] != ':') {
      continue;
    }

    const char *value = line + named + 1;
    const char *end = strstr(value, "\r\n");

    while (*value == ' ' || *value == '\t') {
      value++;
    }

    *length = end ? (size_t)(end - value) : strlen(value);
    return value;
  }

  return nullptr;
}

// what .NET asks an upgrade with: the host, the headers given, then these.
static bool upgrade(websocket *w, CURLU *parts, const char *const *lines,
                    uint32_t count, bool secure, long patience) {
  char *host = nullptr, *port = nullptr, *path = nullptr, *query = nullptr;
  uint8_t raw[16];
  char key[25], expected[29];
  buffer asked = {};
  bool done = false;

  curl_url_get(parts, CURLUPART_HOST, &host, 0);
  curl_url_get(parts, CURLUPART_PORT, &port, 0);
  curl_url_get(parts, CURLUPART_PATH, &path, 0);
  curl_url_get(parts, CURLUPART_QUERY, &query, 0);
  arc4random_buf(raw, sizeof raw);
  base64(raw, sizeof raw, key);

  if (host) {
    char line[1024];
    // the port is named when it is not the one of the scheme.
    bool named = port && strcmp(port, secure ? "443" : "80");
    int n =
      snprintf(line, sizeof line, "GET %s%s%s HTTP/1.1\r\nHost: %s%s%s\r\n",
               path && *path ? path : "/", query ? "?" : "", query ? query : "",
               host, named ? ":" : "", named ? port : "");

    done = n > 0 && (size_t)n < sizeof line && grow(&asked, line, (size_t)n);

    for (uint32_t i = 0; done && i < count; i++) {
      done =
        grow(&asked, lines[i], strlen(lines[i])) && grow(&asked, "\r\n", 2);
    }

    n = snprintf(line, sizeof line,
                 "Connection: Upgrade\r\nUpgrade: websocket\r\n"
                 "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n",
                 key);
    done = done && grow(&asked, line, (size_t)n) &&
           send_all(w, asked.bytes, asked.size);
  }

  curl_free(host);
  curl_free(port);
  curl_free(path);
  curl_free(query);
  free(asked.bytes);

  if (!done) {
    return false;
  }

  uint64_t until = now_ms() + (uint64_t)patience * 1000;
  size_t end = 0;

  for (;;) {
    static const char BLANK[] = "\r\n\r\n";

    if (w->in.size >= 4) {
      const uint8_t *found =
        memmem(w->in.bytes, w->in.size, BLANK, sizeof BLANK - 1);

      if (found) {
        end = (size_t)(found - w->in.bytes) + 4;
        break;
      }
    }

    uint64_t now = now_ms();

    if (now >= until || w->in.size > 65536 || receive(w, until - now) < 0) {
      return false;
    }
  }

  // what follows the answer is the first of the frames.
  w->in.bytes[end - 1] = 0;

  const char *answer = (const char *)w->in.bytes;
  uint8_t digest[CC_SHA1_DIGEST_LENGTH];
  char both[sizeof key + sizeof GUID];
  size_t length = 0;
  const char *accepted = header_of(answer, "Sec-WebSocket-Accept", &length);

  snprintf(both, sizeof both, "%s%s", key, GUID);
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
  // the handshake of a websocket is made of it.
  CC_SHA1(both, (CC_LONG)strlen(both), digest);
#pragma clang diagnostic pop
  base64(digest, sizeof digest, expected);

  if (strncmp(answer, "HTTP/1.1 101", 12) || !accepted ||
      length != strlen(expected) || memcmp(accepted, expected, length)) {
    return false;
  }

  memmove(w->in.bytes, w->in.bytes + end, w->in.size - end);
  w->in.size -= end;
  return true;
}

websocket *websocket_open(const char *url, const char *const *lines,
                          uint32_t count, long patience, bool plain) {
  websocket *w = calloc(1, sizeof *w);
  char address[2048];
  bool secure = true;

  if (!w) {
    return nullptr;
  }

  // curl here knows no websocket: it connects, and the rest is written.
  if (!strncmp(url, "wss://", 6)) {
    snprintf(address, sizeof address, "https://%s", url + 6);
  }
  else if (!strncmp(url, "https://", 8)) {
    snprintf(address, sizeof address, "%s", url);
  }
  else if (plain &&
           (!strncmp(url, "ws://", 5) || !strncmp(url, "http://", 7))) {
    snprintf(address, sizeof address, "http://%s", strstr(url, "://") + 3);
    secure = false;
  }
  else {
    free(w);
    return nullptr;
  }

  CURLU *parts = curl_url();

  w->curl = curl_easy_init();

  if (!parts || !w->curl ||
      curl_url_set(parts, CURLUPART_URL, address, 0) != CURLUE_OK) {
    curl_url_cleanup(parts);
    destroy(w);
    return nullptr;
  }

  curl_easy_setopt(w->curl, CURLOPT_URL, address);
  curl_easy_setopt(w->curl, CURLOPT_CONNECT_ONLY, 1L);
  curl_easy_setopt(w->curl, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1);
  curl_easy_setopt(w->curl, CURLOPT_PROTOCOLS_STR, secure ? "https" : "http");
  curl_easy_setopt(w->curl, CURLOPT_CONNECTTIMEOUT, patience);
  curl_easy_setopt(w->curl, CURLOPT_NOSIGNAL, 1L);

  bool open =
    curl_easy_perform(w->curl) == CURLE_OK &&
    curl_easy_getinfo(w->curl, CURLINFO_ACTIVESOCKET, &w->fd) == CURLE_OK &&
    w->fd != CURL_SOCKET_BAD &&
    upgrade(w, parts, lines, count, secure, patience);

  curl_url_cleanup(parts);

  if (!open) {
    destroy(w);
    return nullptr;
  }

  w->kept = now_ms();
  return w;
}

bool websocket_send(websocket *w, bool binary, const void *bytes,
                    size_t length) {
  return !w->closed && frame(w, binary ? OP_BINARY : OP_TEXT, bytes, length);
}

// takes a whole frame out of what came. 1 when a message ended with it, 0
// when it did not or none is whole yet, -1 when the socket is over.
static int unframe(websocket *w) {
  const uint8_t *in = w->in.bytes;
  size_t at = 2;

  if (w->in.size < at) {
    return 0;
  }

  bool last = in[0] & 0x80, masked = in[1] & 0x80;
  uint8_t opcode = in[0] & 0x0f;
  uint64_t length = in[1] & 0x7f;

  if (length == 126) {
    if (w->in.size < 4) {
      return 0;
    }

    length = (uint64_t)in[2] << 8 | in[3];
    at = 4;
  }
  else if (length == 127) {
    if (w->in.size < 10) {
      return 0;
    }

    length = 0;

    for (int i = 0; i < 8; i++) {
      length = length << 8 | in[2 + i];
    }

    at = 10;
  }

  if (length > MOST) {
    return -1;
  }

  size_t whole = at + (masked ? 4 : 0) + (size_t)length;

  if (w->in.size < whole) {
    return 0;
  }

  uint8_t *body = w->in.bytes + whole - (size_t)length;

  if (masked) {
    for (size_t i = 0; i < length; i++) {
      body[i] ^= in[at + (i & 3)];
    }
  }

  int ended = 0;

  switch (opcode) {
    case OP_CLOSE:
      // answered with the status it gives, unless it is the answer.
      if (!w->closing) {
        frame(w, OP_CLOSE, body, length >= 2 ? 2 : 0);
      }

      ended = -1;
      break;
    case OP_PING:
      frame(w, OP_PONG, body, (size_t)length);
      break;
    case OP_PONG:
      break;
    case OP_TEXT:
    case OP_BINARY:
      w->opcode = opcode;
      w->message.size = 0;
      [[fallthrough]];
    case OP_MORE:
      if (w->message.size + length > MOST ||
          !grow(&w->message, body, (size_t)length)) {
        ended = -1;
      }
      else if (last) {
        ended = 1;
      }

      break;
    default:
      ended = -1;
      break;
  }

  memmove(w->in.bytes, w->in.bytes + whole, w->in.size - whole);
  w->in.size -= whole;
  return ended;
}

websocket_kind websocket_read(websocket *w, uint32_t wait,
                              const uint8_t **bytes, size_t *length) {
  uint64_t until = now_ms() + wait;

  while (!w->closed) {
    uint64_t now = now_ms();

    if (now - w->kept >= KEEP_ALIVE) {
      w->kept += KEEP_ALIVE;

      if (!frame(w, OP_PONG, nullptr, 0)) {
        break;
      }
    }

    size_t before = w->in.size;
    int ended = unframe(w);

    if (ended < 0) {
      break;
    }

    if (ended > 0) {
      *bytes = w->message.bytes;
      *length = w->message.size;
      return w->opcode == OP_TEXT ? WEBSOCKET_TEXT : WEBSOCKET_BINARY;
    }

    // a frame was taken, another may be whole.
    if (w->in.size != before) {
      continue;
    }

    if (now >= until) {
      return WEBSOCKET_NOTHING;
    }

    uint64_t left = until - now, alive = w->kept + KEEP_ALIVE - now;

    if (receive(w, left < alive ? left : alive) < 0) {
      break;
    }
  }

  w->closed = true;
  return WEBSOCKET_CLOSED;
}

void websocket_close(websocket *w, bool politely) {
  static const uint8_t NORMAL[] = {0x03, 0xe8};

  if (!w) {
    return;
  }

  if (politely && !w->closed && frame(w, OP_CLOSE, NORMAL, sizeof NORMAL)) {
    uint64_t until = now_ms() + CLOSING;
    const uint8_t *bytes;
    size_t length;

    w->closing = true;

    for (uint64_t now = now_ms(); now < until; now = now_ms()) {
      if (websocket_read(w, (uint32_t)(until - now), &bytes, &length) ==
          WEBSOCKET_CLOSED) {
        break;
      }
    }
  }

  destroy(w);
}
