#pragma once
#include <httplib.h>
#include "auth/auth.h"
#include "backend/backend_client.h"
#include "config/config.h"
#include "pool/tcp_pool.h"

void register_routes(httplib::Server& srv,
                     const Config& cfg,
                     Auth& auth,
                     BackendClient& backend,
                     TcpPool& pool);
