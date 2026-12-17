// =============================================================================
// Presentation/HttpServer.cpp
// =============================================================================
#include "HttpServer.hpp"

#include "../Phase 1 Code/Shared/Json.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <csignal>
#include <cstdlib>
#include <iostream>

namespace Citu {

std::string UrlDecode(const std::string& Text) {
    std::string Out;
    for (size_t Index = 0; Index < Text.size(); ++Index) {
        if (Text[Index] == '+') {
            Out += ' ';
        } else if (Text[Index] == '%' && Index + 2 < Text.size()) {
            Out += static_cast<char>(std::strtol(Text.substr(Index + 1, 2).c_str(), nullptr, 16));
            Index += 2;
        } else {
            Out += Text[Index];
        }
    }
    return Out;
}

static const char* StatusText(int Status) {
    switch (Status) {
        case 200: return "OK";
        case 400: return "Bad Request";
        case 404: return "Not Found";
        case 413: return "Payload Too Large";
        default: return "Internal Server Error";
    }
}

static bool ReadRequest(int Client, HttpRequest& Request) {
    std::string Data;
    char Buffer[8192];
    size_t HeaderEnd = std::string::npos;
    while (HeaderEnd == std::string::npos) {
        ssize_t Got = recv(Client, Buffer, sizeof Buffer, 0);
        if (Got <= 0) return false;
        Data.append(Buffer, static_cast<size_t>(Got));
        HeaderEnd = Data.find("\r\n\r\n");
        if (Data.size() > (1 << 20) && HeaderEnd == std::string::npos) return false;
    }
    std::string Head = Data.substr(0, HeaderEnd);
    size_t LineEnd = Head.find("\r\n");
    std::string RequestLine = Head.substr(0, LineEnd);
    size_t FirstSpace = RequestLine.find(' '), SecondSpace = RequestLine.rfind(' ');
    if (FirstSpace == std::string::npos || SecondSpace <= FirstSpace) return false;
    Request.Method = RequestLine.substr(0, FirstSpace);
    std::string Target = RequestLine.substr(FirstSpace + 1, SecondSpace - FirstSpace - 1);
    size_t Question = Target.find('?');
    Request.Path = UrlDecode(Target.substr(0, Question));
    if (Question != std::string::npos) {
        std::string Query = Target.substr(Question + 1);
        size_t Start = 0;
        while (Start <= Query.size()) {
            size_t End = Query.find('&', Start);
            if (End == std::string::npos) End = Query.size();
            std::string Pair = Query.substr(Start, End - Start);
            size_t Equals = Pair.find('=');
            if (!Pair.empty())
                Request.Query[UrlDecode(Pair.substr(0, Equals))] = Equals == std::string::npos ? "" : UrlDecode(Pair.substr(Equals + 1));
            Start = End + 1;
        }
    }
    size_t Length = 0;
    size_t Position = 0;
    while ((Position = Head.find("\r\n", Position)) != std::string::npos) {
        Position += 2;
        size_t Colon = Head.find(':', Position);
        size_t Next = Head.find("\r\n", Position);
        if (Colon == std::string::npos || (Next != std::string::npos && Colon > Next)) continue;
        std::string Name = Head.substr(Position, Colon - Position);
        for (char& C : Name) C = static_cast<char>(std::tolower(static_cast<unsigned char>(C)));
        if (Name == "content-length") Length = std::strtoul(Head.c_str() + Colon + 1, nullptr, 10);
    }
    if (Length > (8u << 20)) return false;
    Request.Body = Data.substr(HeaderEnd + 4);
    while (Request.Body.size() < Length) {
        ssize_t Got = recv(Client, Buffer, sizeof Buffer, 0);
        if (Got <= 0) return false;
        Request.Body.append(Buffer, static_cast<size_t>(Got));
    }
    Request.Body.resize(Length);
    return true;
}

static void SendAll(int Client, const std::string& Data) {
    size_t Sent = 0;
    while (Sent < Data.size()) {
        ssize_t Done = send(Client, Data.data() + Sent, Data.size() - Sent, 0);
        if (Done <= 0) return;
        Sent += static_cast<size_t>(Done);
    }
}

bool ServeHttp(int Port, const HttpHandler& Handler) {
    std::signal(SIGPIPE, SIG_IGN);
    int Listener = socket(AF_INET, SOCK_STREAM, 0);
    if (Listener < 0) return false;
    int Yes = 1;
    setsockopt(Listener, SOL_SOCKET, SO_REUSEADDR, &Yes, sizeof Yes);
    sockaddr_in Address{};
    Address.sin_family = AF_INET;
    Address.sin_port = htons(static_cast<uint16_t>(Port));
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);          // this computer only
    if (bind(Listener, reinterpret_cast<sockaddr*>(&Address), sizeof Address) < 0 || listen(Listener, 16) < 0) {
        close(Listener);
        return false;
    }
    while (true) {
        int Client = accept(Listener, nullptr, nullptr);
        if (Client < 0) continue;
        HttpRequest Request;
        HttpResponse Response;
        if (!ReadRequest(Client, Request)) {
            Response.Status = 400;
            Response.Body = "{\"error\": \"bad request\"}";
        } else {
            try {
                Response = Handler(Request);
            } catch (const std::exception& Problem) {
                Response.Status = 500;
                Response.Body = "{\"error\": " + JsonQuote(Problem.what()) + "}";
            }
        }
        std::string Head = "HTTP/1.1 " + std::to_string(Response.Status) + " " + StatusText(Response.Status) +
                           "\r\nContent-Type: " + Response.ContentType +
                           "\r\nContent-Length: " + std::to_string(Response.Body.size()) +
                           "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n";
        SendAll(Client, Head + Response.Body);
        close(Client);
    }
}

}  // namespace Citu
