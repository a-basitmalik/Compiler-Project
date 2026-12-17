// =============================================================================
// Presentation/HttpServer.hpp  -  a very small HTTP/1.1 server (POSIX sockets)
// =============================================================================
// Just enough HTTP for the IDE in a browser: one request per connection,
// GET and POST, a Content-Length body, query strings. It listens on
// 127.0.0.1 only, so nothing outside this computer can reach it.
// =============================================================================
#pragma once

#include <functional>
#include <map>
#include <string>

namespace Citu {

struct HttpRequest {
    std::string Method;                          // GET / POST
    std::string Path;                            // /api/run
    std::map<std::string, std::string> Query;    // ?name=x  (URL-decoded)
    std::string Body;
};

struct HttpResponse {
    int Status = 200;
    std::string ContentType = "application/json; charset=utf-8";
    std::string Body;
};

using HttpHandler = std::function<HttpResponse(const HttpRequest&)>;

// Serves until the process is stopped. Returns false when the port cannot be opened.
bool ServeHttp(int Port, const HttpHandler& Handler);

std::string UrlDecode(const std::string& Text);

}  // namespace Citu
