// SPDX-License-Identifier: GPL-3.0-or-later
#include "socket.h"
#include "machine.h"
#include <utility>
#include <boost/asio.hpp>

namespace standalone {
using boost::asio::ip::tcp;
using boost::system::error_code;
namespace net = boost::asio;

struct UsbSocket::Link {
    net::io_context io;
    tcp::acceptor listener{io};
    tcp::socket socket{io};
    Bytes incoming, outgoing;
    unsigned port;
    bool connected = false;
    size_t sent = 0;
    unsigned packets = 0;

    Link(unsigned number, bool server) : port(number) {
        tcp::endpoint endpoint(net::ip::address_v4::loopback(), number);
        if(server) {
            listener.open(tcp::v4());
            listener.bind(endpoint);
            listener.listen(1);
            listener.non_blocking(true);
        } else {
            socket.async_connect(endpoint, [this](error_code error) {
                if(error) throw std::runtime_error("DUSB connect: " + error.message());
                Connected();
            });
        }
    }

    void Connected() {
        socket.non_blocking(true);
        socket.set_option(tcp::no_delay(true));
        connected = true;
    }

    static bool Ready(error_code error) {
        if(error == net::error::would_block || error == net::error::try_again) return false;
        if(error) throw boost::system::system_error(error);
        return true;
    }

    void Pump(Board& machine) {
        error_code error;
        if(!connected) {
            if(listener.is_open()) {
                listener.accept(socket, error);
                if(!Ready(error)) return;
                Connected();
            } else {
                io.poll();
                if(!connected) return;
            }
        }
        // Bound both buffering and work per slice, including a pipelined host.
        for(int round = 0; round < 32; ++round) {
            if(sent < outgoing.size()) {
                sent += socket.write_some(net::buffer(outgoing.data()+sent, outgoing.size()-sent), error);
                if(!Ready(error) || sent < outgoing.size()) return;
            }
            sent = 0;
            auto used = machine.Packet(incoming, outgoing);
            if(used) {
                incoming.erase(incoming.begin(), incoming.begin()+used);
                ++packets;
                continue;
            }
            uint8_t chunk[2048];
            size_t n = socket.read_some(net::buffer(chunk), error);
            if(error == net::error::eof && !listener.is_open()) {
                machine.Disconnect();
                socket.close();
                connected = false;
                return;
            }
            if(!Ready(error)) return;
            incoming.insert(incoming.end(), chunk, chunk+n);
        }
    }
};

void UsbSocket::Open(Emulator& machine, unsigned port) { Open(machine.Hardware(),port); }
void UsbSocket::Poll(Emulator& machine) { Poll(machine.Hardware()); }
void UsbSocket::Close(Emulator& machine) { Close(machine.Hardware()); }

UsbSocket::UsbSocket() = default;
UsbSocket::~UsbSocket() = default;

void UsbSocket::Open(Board& machine, unsigned port) {
    if(!port || port > 65535) throw std::runtime_error("Invalid USB port");
    Close(machine);
    link = std::make_unique<Link>(port, machine.classic);
}

void UsbSocket::Close(Board& machine) {
    if(link) machine.Disconnect();
    link.reset();
}

void UsbSocket::Poll(Board& machine) {
    if(!link) return;
    try {
        link->Pump(machine);
        if(!link->connected && !link->listener.is_open() && !link->socket.is_open()) link.reset();
    } catch(...) {
        if(link->listener.is_open() && link->connected) {
            machine.Disconnect();
            link->socket.close();
            link->connected = false;
            link->incoming.clear();
            link->outgoing.clear();
            link->sent = 0;
            return;
        }
        Close(machine);
        throw;
    }
}

bool UsbSocket::Connected() const { return link && link->connected; }

std::string UsbSocket::Status() const {
    if(!link) return "USB disconnected";
    std::string label = link->listener.is_open() ? "D11P " : "DUSB ";
    label += "127.0.0.1:" + std::to_string(link->port);
    if(!link->connected) return label + (link->listener.is_open() ? " listening" : " connecting");
    return label + " connected, " + std::to_string(link->packets) + " packets";
}
}
