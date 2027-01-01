// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <deque>
#include <limits>
#include <span>
#include <vector>

namespace standalone {
// DragonBall UART framing. Time is in seconds; deadlines are relative to
// the last board step, so long-running sessions don't lose timing precision.
struct SerialFormat {
    double period = 0;
    unsigned bits = 8, stops = 1;
    bool parity = false, odd = false, sirRx = false, sirTx = false;
    bool invertRx = false, invertTx = false;
    double pulse = 3.0 / 1843200;
};

class SerialLine {
    using Word = uint16_t;
    Word transmit = 0, receive = 0;
    unsigned txBits = 0, rxBits = 0;
    bool line = true, receiveLevel = true;
    static bool Parity(Word word) { return std::popcount(word) & 1; }

public:
    static constexpr double Never = std::numeric_limits<double>::infinity();
    SerialFormat format;
    double tx = Never, rx = Never, release = Never, expand = Never;
    bool Sending() const { return tx != Never; }
    bool Pin() const { return line; }
    double Deadline() const { return std::min({tx, rx, release, expand}); }
    void StopReceiving() {
        rx = expand = Never;
        receiveLevel = true;
    }
    void Reclock(double period) {
        if(period && format.period) {
            tx *= period / format.period;
            rx *= period / format.period;
        }
        format.period = period;
    }
    void Age(double elapsed) {
        tx -= elapsed;
        rx -= elapsed;
        release -= elapsed;
        expand -= elapsed;
    }
    void Start(uint8_t byte, bool wrongParity) {
        Word payload = byte & ((1u << format.bits) - 1);
        unsigned bits = format.bits;
        if(format.parity) {
            payload |= Word(Parity(payload) ^ format.odd ^ wrongParity) << bits;
            ++bits;
        }
        transmit = (payload << 1) | (3u << (bits + 1));
        txBits = 1 + bits + format.stops;
        tx = format.period / 2;
    }
    void Drive(bool bit) {
        line = (format.sirTx ? !bit : bit) ^ format.invertTx;
        release = format.sirTx && !bit ? format.pulse : Never;
    }
    void Input(bool pin) {
        pin ^= format.invertRx;
        if(!format.sirRx) {
            InputBit(pin);
        } else if(!pin) {
            InputBit(false);
            expand = format.period;
        }
    }
    void InputBit(bool bit) {
        if(!bit && receiveLevel && rx == Never && format.period) {
            rx = format.period * 1.5;
            receive = 0;
            rxBits = 0;
        }
        receiveLevel = bit;
    }
    void Release() {
        release = Never;
        line = format.invertTx;
    }
    void Expand() {
        expand = Never;
        InputBit(true);
    }
    bool TxBit() {
        if(!txBits) {
            tx = Never;
            return true;
        }
        --txBits;
        bool bit = transmit & 1;
        transmit >>= 1;
        tx = format.period;
        return bit;
    }
    // Error bits use the VZ URX register layout. A completed zero byte is
    // distinct from a receiver that is still accumulating bits.
    bool Sample(Word& result) {
        unsigned payloadBits = format.bits + format.parity;
        if(rxBits < payloadBits && receiveLevel) receive |= Word(1u << rxBits);
        if(rxBits >= payloadBits && !receiveLevel) receive |= 0x400;
        ++rxBits;
        if(rxBits < payloadBits + format.stops) {
            rx = format.period;
            return false;
        }
        rx = Never;
        result = receive & (0x400 | ((1u << format.bits) - 1));
        if(format.parity && (Parity(receive & ((1u << payloadBits)-1)) != format.odd))
            result |= 0x100;
        if((result & 0x400) && !(result & 255)) result |= 0x200;
        return true;
    }
};

class VzUart {
    using Word = uint16_t;
    using Byte = uint8_t;
    static constexpr Word Enabled = 0x8000, RxEnabled = 0x4000, TxEnabled = 0x2000;
    static constexpr Word Break = 0x1000, IgnoreCts = 0x0800, CtsDelta = 0x0100;
    static constexpr Word Full = 0x8000, Half = 0x4000, Ready = 0x2000, Old = 0x1000;
    static constexpr double Never = SerialLine::Never;
    std::array<Word,7> regs{0,2,0,0,0,0,0x0102};
    std::array<Word,64> receive{};
    std::array<Byte,64> transmit{};
    unsigned rxHead = 0, rxCount = 0, txHead = 0, txCount = 0;
    Byte lastByte = 0;
    bool second, cts = true, old = false, deferred = false;
    SerialLine uart, peer;
    double age = Never;
    bool attached = false;
    std::deque<Byte> input;
    std::vector<Byte> output;

    unsigned RxCapacity() const { return second ? 64 : 12; }
    unsigned TxCapacity() const { return second ? 64 : 8; }
    unsigned RxThreshold() const { return second ? 4 * (regs[6] & 15) : 8; }
    bool Receiving() const { return (regs[0] & (Enabled | RxEnabled)) == (Enabled | RxEnabled); }
    bool Transmitting() const { return (regs[0] & (Enabled | TxEnabled)) == (Enabled | TxEnabled); }
    bool RtsBusy() const {
        if(!(regs[4] & 0x80)) return !(regs[4] & 0x40);
        unsigned threshold = second && (regs[4] & 0x100) ? 63 : RxThreshold();
        return threshold && rxCount >= threshold;
    }
    Word RxStatus() const {
        return (rxCount == RxCapacity() ? Full : 0) |
               (RxThreshold() && rxCount >= RxThreshold() ? Half : 0) |
               (rxCount ? Ready : 0) | (rxCount && old ? Old : 0);
    }
    Word TxStatus() const {
        Word result = regs[3] | (cts ? 0x200 : 0) | (uart.Sending() || txCount ? 0x400 : 0);
        if(!(regs[0] & Enabled)) return result;
        unsigned free = TxCapacity() - txCount;
        unsigned threshold = (regs[6] >> 8) & 15;
        bool half = second ? threshold && free >= 4 * threshold : txCount < 4;
        return result | (txCount ? 0 : Full) | (half ? Half : 0) | (free ? Ready : 0);
    }
    void Configure() {
        unsigned select = (regs[5] >> 8) & 7;
        double fractional = select == 7 ? (second ? 1 : 0) :
            double(1u << (select+1)) + double(regs[5] & 255) / (1u << (7-select));
        double divisor = regs[5] & 0x8000 ? fractional : 65 - (regs[1] & 63);
        // Neither Neo board connects the external UART clock.
        bool clocked = divisor && !(regs[1] & 0x800) && !(regs[4] & 0xc800);
        double period = clocked ? divisor * (1u << ((regs[1] >> 8) & 7)) *
            (regs[0] & 0x1000 ? 1 : 16) / Clock : 0;
        if(!period && uart.Sending()) {
            deferred = true;
            return;
        }
        if(age != Never && uart.format.period) age *= period / uart.format.period;
        uart.Reclock(period);
        uart.format.bits = regs[0] & 0x100 ? 8 : 7;
        uart.format.stops = regs[0] & 0x200 ? 2 : 1;
        uart.format.parity = regs[0] & 0x800;
        uart.format.odd = regs[0] & 0x400;
        uart.format.sirRx = regs[4] & 0x20;
        uart.format.sirTx = regs[4] & 0x420;
        uart.format.invertRx = regs[4] & 8;
        uart.format.invertTx = regs[4] & 4;
        uart.format.pulse = fractional ? 3 * fractional / Clock : period * 3 / 16;
        deferred = false;
        if(!uart.Sending()) uart.Drive(!(regs[3] & Break));
    }
    void StartFrames() {
        if(!uart.Sending() && txCount && Transmitting() &&
           (regs[3] & IgnoreCts || !cts) && uart.format.period) {
            uart.Start(transmit[txHead], regs[4] & 0x2000);
            txHead = (txHead+1) % TxCapacity();
            --txCount;
        }
        if(attached && !peer.Sending() && !input.empty() && !RtsBusy()) {
            peer.Start(input.front(), false);
            input.pop_front();
        }
    }
    void Received(Word value) {
        if(rxCount == RxCapacity()) {
            rxHead = (rxHead+1) % RxCapacity();
            --rxCount;
            value |= 0x800;
        }
        receive[(rxHead+rxCount) % RxCapacity()] = value;
        ++rxCount;
        old = false;
        age = uart.format.period * 30;
    }

public:
    unsigned Clock = 33161216;
    explicit VzUart(bool channelTwo = false) : second(channelTwo) { Configure(); }
    void SetClock(unsigned hz) {
        if(hz && Clock != hz) {
            Clock = hz;
            Configure();
        }
    }
    bool Interrupt() const {
        Word ctl = regs[0];
        return (Receiving() && ((RxStatus() >> 10) & (ctl & 0x38) ||
                                ((ctl & 0x80) && old && rxCount))) ||
               (Transmitting() && ((TxStatus() >> 13) & ctl & 7)) ||
               ((ctl & Enabled) && (ctl & 0x40) && (regs[3] & CtsDelta));
    }
    Word Read(unsigned index, Word mask) {
        if(index == 3) return TxStatus();
        if(index != 2) return regs[index];
        Word result = RxStatus() | (rxCount ? receive[rxHead] : lastByte);
        if((mask & 0xff) && rxCount) {
            lastByte = receive[rxHead];
            rxHead = (rxHead+1) % RxCapacity();
            --rxCount;
            old = false;
            age = rxCount ? uart.format.period * 30 : Never;
            StartFrames();
        }
        return result;
    }
    void Write(unsigned index, Word value, Word mask) {
        static constexpr Word writable[] = {0xffff,0x2f3f,0,0x1900,0xfcfc,0x87ff,0x0f0f};
        Word before = regs[index];
        Word bits = mask & (index == 4 && second ? 0xfdfc : writable[index]);
        regs[index] ^= (regs[index] ^ value) & bits;
        if(index == 0 && ((before ^ regs[0]) & (Enabled | RxEnabled))) {
            rxHead = rxCount = 0;
            old = false;
            age = Never;
            uart.StopReceiving();
        }
        if(!Transmitting()) txHead = txCount = 0;
        if(index == 3 && (mask & 0xff) && Transmitting() && txCount < TxCapacity()) {
            transmit[(txHead+txCount) % TxCapacity()] = value;
            ++txCount;
        }
        if(index == 0 || index == 1 || index == 4 || index == 5) {
            if(uart.Sending()) deferred = true;
            else Configure();
        }
        if(index == 3 && ((before ^ regs[3]) & Break) && !uart.format.sirTx)
            uart.Drive(!(regs[3] & Break));
        StartFrames();
    }
    void Attach(unsigned baud, bool sir, unsigned bits, bool parity, bool odd) {
        attached = baud != 0;
        peer = {};
        input.clear();
        if(attached) {
            peer.format = {1.0/baud, bits, 1, parity, odd, sir, sir};
            peer.Drive(true);
        }
        if(cts == attached) regs[3] |= CtsDelta;
        cts = !attached;
        StartFrames();
    }
    void Queue(std::span<const Byte> bytes) {
        if(attached) input.insert(input.end(), bytes.begin(), bytes.end());
        StartFrames();
    }
    std::vector<Byte> TakeOutput() {
        std::vector<Byte> bytes;
        bytes.swap(output);
        return bytes;
    }
    void Restart() {
        auto format = peer.format;
        auto captured = TakeOutput();
        bool mounted = attached;
        *this = VzUart(second);
        attached = mounted;
        cts = !attached;
        peer.format = format;
        peer.Drive(true);
        output.swap(captured);
    }
    double Deadline() const { return std::min({uart.Deadline(), peer.Deadline(), age}); }
    void Advance(double elapsed) {
        for(double next = Deadline(); next <= elapsed; next = Deadline()) {
            uart.Age(next);
            peer.Age(next);
            age -= next;
            elapsed -= next;
            if(uart.expand <= 0) uart.Expand();
            if(peer.expand <= 0) peer.Expand();
            if(age <= 0) {
                old = rxCount != 0;
                age = Never;
            }
            Word value;
            if(uart.rx <= 0 && uart.Sample(value)) Received(value);
            if(peer.rx <= 0 && peer.Sample(value)) output.push_back(value);
            bool uartPin = uart.Pin(), peerPin = peer.Pin();
            if(uart.release <= 0) uart.Release();
            if(peer.release <= 0) peer.Release();
            if(uart.tx <= 0) {
                bool bit = uart.TxBit() && !(regs[3] & Break);
                uart.Drive(bit);
                if(Receiving() && (regs[4] & 0x1000)) uart.InputBit(bit);
                if(deferred && !uart.Sending()) Configure();
            }
            if(peer.tx <= 0) peer.Drive(peer.TxBit());
            if(attached && uart.Pin() != uartPin) peer.Input(uart.Pin() ^ (peer.format.sirRx && uart.format.sirTx));
            if(Receiving() && uart.Pin() != uartPin && (regs[4] & 0x10)) uart.Input(!uart.Pin());
            if(attached && Receiving() && peer.Pin() != peerPin && !(regs[4] & 0x1010))
                uart.Input(peer.Pin() ^ (uart.format.sirRx && peer.format.sirTx));
            StartFrames();
        }
        uart.Age(elapsed);
        peer.Age(elapsed);
        age -= elapsed;
    }
};
}
