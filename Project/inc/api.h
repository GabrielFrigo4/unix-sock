#ifndef API_H
#define API_H

#include "http.h"
#include <stdbool.h>

[[nodiscard]] bool api_init(void);
[[nodiscard]] bool api_handle_request(const http_request_t *req, bool keep_alive, http_reply_t *reply);

#endif
