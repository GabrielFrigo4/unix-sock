#ifndef API_H
#define API_H

#include "http.h"
#include <stdbool.h>

[[nodiscard]] bool api_init(void);
[[nodiscard]] bool api_handle_request(int client_socket, http_request_t *req);

#endif
