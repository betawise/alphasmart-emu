// SPDX-License-Identifier: GPL-3.0-or-later
#include "instrumentation.h"
#include <nanobind/nanobind.h>
#include <nanobind/stl/string_view.h>
#include <nanobind/stl/vector.h>
#include <nanobind/stl/optional.h>

namespace nb = nanobind;
using namespace standalone;
using namespace nb::literals;

namespace {
struct PythonBoard : Instrumented {
    struct Tap {
        Range range;
        nb::callable callback;
    };
    std::vector<Tap> taps[2];

    explicit PythonBoard(nb::bytes image, std::string_view id) {
        // Image-size inference exists only for old Neo(image) callers.
        auto model = id.empty() ? (image.size() == 0x200000 ? Model::Neo : Model::Neo2) : ParseModel(id);
        if(!IsNeo(model) || image.size() != FlashSize(model))
            throw std::invalid_argument("expected matching Neo or Neo2 flash geometry");
        auto data = static_cast<const u8*>(image.data());
        board.Load(Media{model, Bytes(data, data + image.size()), {}, 0});
        setModel(moira::CPUModel::M68000);
        reset();
    }

    u16 Dispatch(bool writing, u32 address, u16 data, u16 mask) const override {
        auto& list = taps[writing];
        for(size_t i = 0, count = list.size(); i < count; ++i) {
            if(!list[i].range.Covers(address, mask)) continue;
            // The callback can add a return tap and reallocate the vector.
            auto callback = list[i].callback;
            callback(address, data, mask);
        }
        return data;
    }

    void TapBus(bool write, u32 first, u32 last, nb::callable callback) {
        MarkTap(write, first, last);
        taps[write].push_back({{first, last}, std::move(callback)});
    }

    void ClearTaps() {
        if(inTap) throw std::logic_error("cannot clear active tap");
        for(auto& list : taps) list.clear();
        watched = {};
    }

    uint64_t Until(uint64_t deadline, const std::vector<u32>& stops) {
        Run(deadline, stops, [](Board&) {});
        return board.ticks;
    }

    nb::object EndWatch() {
        watch.reset();
        if(!hit) return nb::none();
        return nb::make_tuple(hit->address, hit->data, hit->mask);
    }

    u32 EndStack() {
        if(!stack) throw std::logic_error("stack monitor inactive");
        stack.reset();
        return lowestSP;
    }

    void Key(unsigned row, u8 mask, bool down) {
        auto& bits = board.keys.rows.at(row);
        if(down) bits &= ~mask;
        else bits |= mask;
        board.UpdateKeys(true);
    }

    nb::bytes Ram(u32 start, size_t size) const {
        if(start > board.ram.size() || size > board.ram.size() - start)
            throw std::out_of_range("RAM read");
        return nb::bytes(board.ram.data() + start, size);
    }

    void Restore(u32 start, nb::bytes data) {
        if(start > board.ram.size() || data.size() > board.ram.size() - start)
            throw std::out_of_range("RAM write");
        std::copy_n(static_cast<const u8*>(data.data()), data.size(), board.ram.data() + start);
    }

    nb::bytes Display() const {
        Bytes bytes;
        bytes.reserve(2 * (board.lcd[0].ram.size() + 7));
        for(auto& lcd : board.lcd) {
            bytes.insert(bytes.end(), lcd.ram.begin(), lcd.ram.end());
            bytes.insert(bytes.end(), {lcd.start, lcd.on, lcd.adc, lcd.flip, lcd.reverse, lcd.all, 0});
        }
        return nb::bytes(bytes.data(), bytes.size());
    }
};
}

NB_MODULE(alpha_board, module) {
    nb::class_<PythonBoard>(module, "Board")
        .def(nb::init<nb::bytes, std::string_view>(), "image"_a, "model"_a = "")
        .def("run", &PythonBoard::Until, "deadline"_a, "pcs"_a = std::vector<u32>{})
        .def_prop_ro("ticks", [](const PythonBoard& cpu) { return cpu.board.ticks; })
        .def("register", &PythonBoard::Register, "name"_a, "value"_a = nb::none())
        .def("memory", &PythonBoard::Memory, "address"_a, "width"_a, "value"_a = nb::none())
        .def("watch", &PythonBoard::Watch)
        .def("end_watch", &PythonBoard::EndWatch)
        .def("begin_stack", &PythonBoard::BeginStack)
        .def("end_stack", &PythonBoard::EndStack)
        .def("tap", &PythonBoard::TapBus)
        .def("clear_taps", &PythonBoard::ClearTaps)
        .def("key", &PythonBoard::Key)
        .def("ram", &PythonBoard::Ram)
        .def("restore", &PythonBoard::Restore)
        .def("display", &PythonBoard::Display);
    module.attr("Neo") = module.attr("Board"); // Historical instrumentation API.
}
