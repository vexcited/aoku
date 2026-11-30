#ifndef AOKU_WEBSOCKET_H
#define AOKU_WEBSOCKET_H

#include <stddef.h>
#include <stdint.h>

// a websocket as .NET's ClientWebSocket opens and keeps one, in its bytes:
// lazer listens to the site through two of them. nothing here is safe from
// two threads at once.

typedef struct websocket websocket;

typedef enum : uint8_t {
  // nothing came in the time given.
  WEBSOCKET_NOTHING,
  WEBSOCKET_TEXT,
  WEBSOCKET_BINARY,
  // the other side closed it, or it broke.
  WEBSOCKET_CLOSED,
} websocket_kind;

// opens `url`, wss or https, and ws or http as well when `plain`. `lines`
// are the headers asked with, written after the host in their order. waits
// up to `patience` seconds. nullptr without it.
websocket *websocket_open(const char *url, const char *const *lines,
                          uint32_t count, long patience, bool plain);
// a whole message. false when it could not be sent.
bool websocket_send(websocket *w, bool binary, const void *bytes,
                    size_t length);
// the next whole message, waited for up to `wait` milliseconds. its bytes
// last until the next call. what keeps the socket alive is sent from here.
websocket_kind websocket_read(websocket *w, uint32_t wait,
                              const uint8_t **bytes, size_t *length);
// .NET's CloseAsync when `politely`, saying it is a normal closure and
// waiting a moment for the answer. its Abort otherwise, which says nothing.
void websocket_close(websocket *w, bool politely);

#endif
