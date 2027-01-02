// SPDX-License-Identifier: GPL-3.0-or-later
#include "socket.h"
#include "files.h"
#include <algorithm>
#include <array>
#include <wx/wx.h>
#include <wx/dcbuffer.h>
#include <wx/filename.h>
#include <wx/numdlg.h>
#include <wx/progdlg.h>
#include <wx/stdpaths.h>
#include <chrono>
#include <map>

namespace {
using namespace standalone;
using Clock = std::chrono::steady_clock;
constexpr char AppTitle[] = "AlphaSmart Emulator";

std::filesystem::path Path(const wxString& name) {
#ifdef _WIN32
    return name.ToStdWstring();
#else
    return name.ToStdString(wxConvFile);
#endif
}

unsigned Usage(int key, bool neo) {
    if(key >= 'A' && key <= 'Z') return key - 'A' + 4;
    if(key >= '1' && key <= '9') return key - '1' + 30;
    if(key >= WXK_F1 && key <= WXK_F8) return key - WXK_F1 + 58;
    switch(key) {
    case '0': return 39;
    case WXK_RETURN: return 40;
    case WXK_NUMPAD_ENTER: return neo ? 40 : 88;
    case WXK_ESCAPE: return 41;
    case WXK_BACK: return 42;
    case WXK_TAB: return 43;
    case ' ': return 44;
    case '-': return 45;
    case '=': return 46;
    case '[': return 47;
    case ']': return 48;
    case '\\': return 49;
    case ';': return 51;
    case '\'': return 52;
    case '`': return 53;
    case ',': return 54;
    case '.': return 55;
    case '/': return 56;
    case WXK_CAPITAL: return 57;
    case WXK_F9: return neo ? 88 : 66;
    case WXK_F10: return neo ? 256 : 67;
    case WXK_F11: return neo ? 67 : 68;
    case WXK_F12: return neo ? 68 : 69;
    case WXK_F13: return 69;
    case WXK_F14: return 66;
    case WXK_DELETE: return 76;
    case WXK_HOME: return 74;
    case WXK_END: return 77;
    case WXK_RIGHT: return 79;
    case WXK_LEFT: return 80;
    case WXK_DOWN: return 81;
    case WXK_UP: return 82;
    case WXK_CONTROL: return 224;
    case WXK_SHIFT: return 225;
    case WXK_ALT: return 226;
    case WXK_WINDOWS_LEFT: case WXK_WINDOWS_RIGHT: return 227;
    default: return 0;
    }
}

enum { NeoFolder = wxID_HIGHEST+1, Neo2Folder, ClassicFolder, InstallFile, Restart,
       Pause, Fast, AttachCable, Unplug, SaveCopy, AttachPrinter, PrintKey, SavePrintout };

class Desktop final : public wxFrame {
    wxTimer timer{this};
    wxPanel* screen;
    std::unique_ptr<Emulator> machine;
    UsbSocket usb;
    wxString session;
    wxString firmware;
    wxBitmap bitmap;
    Bytes previous;
    Clock::time_point last, nextFrame{};
    int64_t fractionalTicks = 0;
    struct Press { uint64_t until; bool held; };
    std::map<unsigned, Press> pressed;
    bool busy = false;

    void Release() {
        pressed.clear();
        if(machine) machine->ReleaseKeys();
    }

    void PressKey(unsigned usage, bool held) {
        if(!machine || !usage || pressed.count(usage)) return;
        pressed[usage] = {machine->Ticks()+2458, held};
        machine->Key(usage, true);
    }

    void Key(wxKeyEvent& event) {
        if(!machine) return;
        unsigned usage = Usage(event.GetKeyCode(), IsNeo(machine->Device()));
        if(!usage) { event.Skip(); return; }
        if(event.GetEventType() == wxEVT_KEY_DOWN) PressKey(usage, true);
        else if(pressed.count(usage)) pressed[usage].held = false;
    }

    void Draw(wxPaintEvent&) {
        wxAutoBufferedPaintDC dc(screen);
        dc.SetBackground(wxBrush("#283937"));
        dc.Clear();
        auto size = screen->GetClientSize();
        if(!bitmap.IsOk()) {
            dc.SetTextForeground("#e1edd6");
            dc.DrawLabel("Choose a firmware folder from the File menu", screen->GetClientRect(), wxALIGN_CENTER);
            return;
        }
        int zoom = std::max(1, std::min((size.x-24)/bitmap.GetWidth(), (size.y-24)/bitmap.GetHeight()));
        auto image = bitmap.ConvertToImage().Scale(bitmap.GetWidth()*zoom,
            bitmap.GetHeight()*zoom, wxIMAGE_QUALITY_NEAREST);
        dc.DrawBitmap(wxBitmap(image), (size.x-image.GetWidth())/2, (size.y-image.GetHeight())/2);
    }

    void Tick(wxTimerEvent&) {
        if(!machine || busy) return;
        auto now = Clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(now-last).count();
        last = now;
        auto menu = GetMenuBar();
        if(!menu->IsChecked(Pause)) {
            auto scaled = std::clamp<int64_t>(elapsed, 0, 50000)*32768 + fractionalTicks;
            auto ticks = scaled / 1000000;
            fractionalTicks = scaled % 1000000;
            if(menu->IsChecked(Fast)) ticks *= 4;
            while(ticks > 0) {
                auto step = std::min<int64_t>(ticks, 256);
                try {
                    machine->Run(step);
                } catch(const std::exception& error) {
                    menu->Check(Pause, true);
                    SetStatusText("Paused: " + wxString::FromUTF8(error.what()));
                    return;
                }
                ticks -= step;
                for(auto it = pressed.begin(); it != pressed.end();) {
                    if(!it->second.held && machine->Ticks() >= it->second.until) {
                        machine->Key(it->first, false);
                        it = pressed.erase(it);
                    } else ++it;
                }
                try { usb.Poll(*machine); }
                catch(const std::exception& e) { SetStatusText(wxString::FromUTF8(e.what())); }
            }
        }
        // USB/IP enumeration requires many sequential transactions within
        // the Manager reconnect deadline. Service USB between LCD refreshes.
        int interval = usb.Connected() ? 1 : 8;
        if(timer.GetInterval() != interval) timer.Start(interval);
        if(now < nextFrame) return;
        nextFrame = now + std::chrono::milliseconds(8);
        SetStatusText(usb.Status(), 1);
        auto pixels = machine->Frame();
        if(previous == pixels) return;
        wxImage image(machine->Width(), machine->Height());
        auto out = image.GetData();
        for(auto bit : pixels) {
            *out++ = bit ? 29 : 195;
            *out++ = bit ? 46 : 208;
            *out++ = bit ? 48 : 166;
        }
        previous.swap(pixels);
        bitmap = wxBitmap(image);
        screen->Refresh(false);
    }

    void Save(const wxString& path) {
        if(!machine) return;
        auto bytes = machine->Save();
        wxTempFile file(path);
        if(!file.IsOpened() || !file.Write(bytes.data(), bytes.size()) || !file.Commit())
            throw std::runtime_error("Could not save session");
        SetStatusText("Saved " + path);
    }

    void UpdateTitle() {
        wxString title = AppTitle;
        title += " - " + wxString::FromUTF8(std::string(ModelId(machine->Device())));
        if(!session.empty()) title += " - " + session;
        SetTitle(title);
    }

    void Command(wxCommandEvent& event) {
        busy = true;
        Release();
        try {
            int id = event.GetId();
            if(id == wxID_EXIT) {
                Close();
                busy = false;
                return;
            }
            if(id == wxID_ABOUT) {
                wxMessageBox("AlphaSmart Emulator for Neo, Neo2 and 3000\n"
                             "Powered by the Moira 68k CPU core by Dirk W. Hoffmann.",
                             AppTitle, wxOK | wxICON_INFORMATION, this);
            } else if(id == NeoFolder || id == Neo2Folder || id == ClassicFolder) {
                wxDirDialog choose(this, "Select the folder containing both OS files and AlphaWord Plus",
                                   {}, wxDD_DIR_MUST_EXIST);
                if(choose.ShowModal() == wxID_OK)
                    Open(id == NeoFolder ? Model::Neo : id == Neo2Folder ? Model::Neo2 : Model::AS3000,
                         choose.GetPath(), {});
            } else if(machine) {
                if(id == wxID_SAVE) Save(session);
                if(id == wxID_OPEN) {
                    wxFileDialog choose(this, "Open session for current firmware", {}, {}, "*.asmstate",
                                        wxFD_OPEN | wxFD_FILE_MUST_EXIST);
                    if(choose.ShowModal() == wxID_OK)
                        Open(machine->Device(), firmware, choose.GetPath());
                }
                if(id == SaveCopy) {
                    wxFileDialog choose(this, "Save and switch session", {}, {}, "*.asmstate",
                                        wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
                    if(choose.ShowModal() == wxID_OK) {
                        Save(choose.GetPath());
                        session = choose.GetPath();
                        UpdateTitle();
                    }
                }
                if(id == InstallFile) {
                    wxFileDialog choose(this, "Install SmartApplet and restart", {}, {},
                        "SmartApplets|*.os3kapp;*.OS3KApp|All files|*", wxFD_OPEN | wxFD_FILE_MUST_EXIST);
                    if(choose.ShowModal() == wxID_OK) {
                        auto applet = ReadFile(Path(choose.GetPath()));
                        usb.Close(*machine);
                        wxProgressDialog dialog("Install SmartApplet", "Preparing firmware...",
                            100, this, wxPD_APP_MODAL | wxPD_CAN_ABORT | wxPD_AUTO_HIDE);
                        machine->AddApplet(applet, [&](size_t done, size_t total) {
                            return dialog.Update(int(100 * done / total), "Installing through Manager...");
                        });
                        dialog.Update(100);
                        Save(session);
                    }
                }
                if(id == Restart) {
                    usb.Close(*machine);
                    machine->Reset();
                }
                if(id == AttachCable) {
                    bool neo = IsNeo(machine->Device());
                    long port = wxGetNumberFromUser(neo ? "Connect to a local DUSB host" : "Listen for a local D11P host",
                        "TCP port", "USB cable", neo ? 5555 : 13240, 1, 65535, this);
                    if(port > 0) usb.Open(*machine, port);
                }
                if(id == Unplug) usb.Close(*machine);
                if(id == AttachPrinter)
                    machine->AttachPrinter(GetMenuBar()->IsChecked(AttachPrinter));
                if(id == PrintKey) PressKey(66, false);
                if(id == SavePrintout) {
                    auto bytes = machine->PrinterOutput();
                    if(bytes.empty()) {
                        SetStatusText("No USB print output yet");
                    } else {
                        wxFileDialog choose(this, "Save USB printout", {}, "alphaword.prn",
                                            "Print files|*.prn", wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
                        if(choose.ShowModal() == wxID_OK) {
                            wxTempFile file(choose.GetPath());
                            if(!file.IsOpened() || !file.Write(bytes.data(), bytes.size()) || !file.Commit())
                                throw std::runtime_error("Could not save USB printout");
                            SetStatusText("Saved " + choose.GetPath());
                        }
                    }
                }
                if(id == Pause) SetStatusText(GetMenuBar()->IsChecked(Pause) ? "Paused" : "Running");
            }
        } catch(const std::exception& e) {
            if(machine && event.GetId() == AttachPrinter)
                GetMenuBar()->Check(AttachPrinter, machine->PrinterAttached());
            wxMessageBox(wxString::FromUTF8(e.what()), AppTitle, wxOK | wxICON_ERROR, this);
        }
        last = Clock::now();
        busy = false;
        screen->SetFocus();
    }

public:
    Desktop() : wxFrame(nullptr, wxID_ANY, AppTitle) {
        auto bar = new wxMenuBar;
        auto file = new wxMenu;
        file->Append(NeoFolder, "Open Neo firmware folder...");
        file->Append(Neo2Folder, "Open Neo2 firmware folder...");
        file->Append(ClassicFolder, "Open 3000 firmware folder...");
        file->Append(InstallFile, "Install SmartApplet...");
        file->AppendSeparator();
        file->Append(wxID_OPEN, "Open session...");
        file->Append(wxID_SAVE, "&Save session");
        file->Append(SaveCopy, "Save session as...");
        file->Append(wxID_EXIT, "&Quit");
        bar->Append(file, "&File");
        auto device = new wxMenu;
        device->AppendCheckItem(Pause, "Pause");
        device->AppendCheckItem(Fast, "Fast forward (4x)");
        device->Append(Restart, "Restart");
        device->AppendSeparator();
        device->Append(AttachCable, "Attach USB socket...");
        device->Append(Unplug, "Disconnect USB");
        device->AppendSeparator();
        device->AppendCheckItem(AttachPrinter, "Connect USB printer");
        device->Append(PrintKey, "Press Print key");
        device->Append(SavePrintout, "Save USB printout...");
        bar->Append(device, "Device");
        auto help = new wxMenu;
        help->Append(wxID_ABOUT, "&About AlphaSmart Emulator");
        bar->Append(help, "&Help");
        SetMenuBar(bar);
        EnableDevice(false);
        CreateStatusBar(2);
        int widths[] = {-3,-2};
        SetStatusWidths(2, widths);
        auto layout = new wxBoxSizer(wxVERTICAL);
        screen = new wxPanel(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxWANTS_CHARS);
        screen->SetBackgroundStyle(wxBG_STYLE_PAINT);
        layout->Add(screen, 1, wxEXPAND);
        auto row = new wxBoxSizer(wxHORIZONTAL);
        for(int i=0; i<11; ++i) {
            wxString label = i<8 ? wxString::Format("File %d", i+1) :
                wxString(i==8 ? "Applets" : i==9 ? "Spell" : "Find");
            auto button = new wxButton(this, wxID_ANY, label, wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
            button->Bind(wxEVT_BUTTON, [this,i](wxCommandEvent&) {
                screen->SetFocus();
                PressKey(i<8 ? 58+i : i==8 ? 88 : i==9 ? 67 : 68, false);
            });
            row->Add(button, 1, wxALL, 2);
        }
        layout->Add(row, 0, wxEXPAND | wxALL, 5);
        SetSizer(layout);
        SetMinClientSize(wxSize(std::max(560, row->GetMinSize().x+10), 210));
        SetClientSize(wxSize(846, 280));
        screen->Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent&) { screen->SetFocus(); });
        screen->Bind(wxEVT_PAINT, &Desktop::Draw, this);
        screen->Bind(wxEVT_SIZE, [this](wxSizeEvent& e) { screen->Refresh(); e.Skip(); });
        screen->Bind(wxEVT_KEY_DOWN, &Desktop::Key, this);
        screen->Bind(wxEVT_KEY_UP, &Desktop::Key, this);
        screen->Bind(wxEVT_KILL_FOCUS, [this](wxFocusEvent& e) { Release(); e.Skip(); });
        Bind(wxEVT_MENU, &Desktop::Command, this);
        Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent& event) {
            timer.Stop();
            try { Save(session); }
            catch(const std::exception& e) {
                if(event.CanVeto() && wxMessageBox("Save failed. Quit and lose unsaved changes?",
                    AppTitle, wxYES_NO | wxNO_DEFAULT, this) != wxYES) {
                    event.Veto();
                    timer.Start(8);
                    return;
                }
            }
            Destroy();
        });
        Bind(wxEVT_TIMER, &Desktop::Tick, this);
        timer.Start(8);
        screen->SetFocus();
    }

    ~Desktop() override {
        // GTK can deliver a final focus loss while destroying the LCD panel.
        // Its key release handler needs the machine and pressed map alive.
        timer.Stop();
        DestroyChildren();
    }

    void EnableDevice(bool enabled) {
        auto menu = GetMenuBar();
        for(int id : std::array<int, 4>{wxID_OPEN, wxID_SAVE, SaveCopy, InstallFile})
            menu->Enable(id, enabled);
        menu->EnableTop(1, enabled);
        bool printers = enabled && IsNeo(machine->Device());
        menu->Enable(AttachPrinter, printers);
        menu->Enable(PrintKey, printers);
        menu->Enable(SavePrintout, printers);
        menu->Check(AttachPrinter, printers && machine->PrinterAttached());
    }

    void Open(Model model, const wxString& folder, wxString path, unsigned port = 0) {
        auto media = ReadMedia(model, Path(folder));
        if(path.empty()) {
            auto dir = wxStandardPaths::Get().GetUserLocalDataDir();
            if(!wxFileName::DirExists(dir) && !wxFileName::Mkdir(dir, 0700, wxPATH_MKDIR_FULL))
                throw std::runtime_error("Cannot create session directory");
            path = wxFileName(dir, wxString::Format("%08x.asmstate", media.identity)).GetFullPath();
        }
        Save(session);
        Bytes bytes;
        if(wxFileExists(path)) {
            bytes = ReadFile(Path(path));
            if(bytes.empty()) throw std::runtime_error("Empty session file");
        }
        auto next = std::make_unique<Emulator>(media, bytes);
        if(machine) usb.Close(*machine);
        machine.swap(next);
        EnableDevice(true);
        session = path;
        firmware = folder;
        last = Clock::now();
        UpdateTitle();
        SetStatusText(bytes.empty() ? "First boot: Y, then Enter when asked to restart" :
                      "Reopening saved session");
        if(port) usb.Open(*machine, port);
    }
};

class Application : public wxApp {
public:
    bool OnInit() override {
        SetAppName("alphasmart");
        SetAppDisplayName(AppTitle);
        Model model = Model::Neo2;
        wxString dir, session;
        unsigned long port = 0;
        for(int i=1; i<argc; i+=2) {
            wxString arg = argv[i];
            wxString value = i+1<argc ? argv[i+1] : wxString{};
            if(arg == "--model") {
                try { model = ParseModel(value.ToStdString()); }
                catch(const std::exception& error) {
                    wxFprintf(stderr, "%s\n", wxString::FromUTF8(error.what()));
                    return false;
                }
            } else if(arg == "--firmware") dir = value;
            else if(arg == "--neo" || arg == "--as3000") {
                // Preserve the historical --neo meaning for existing sessions.
                model = arg == "--neo" ? Model::Neo2 : Model::AS3000;
                dir = value;
            } else if(arg == "--session") session = value;
            else if(arg == "--usb" && value.ToULong(&port) && port && port <= 65535) continue;
            else value.clear();
            if(value.empty()) {
                wxFprintf(stderr, "alphasmart --model Neo|Neo2|3000 --firmware DIR [--session FILE] [--usb PORT]\n");
                return false;
            }
        }
        if(dir.empty() && (port || !session.empty())) {
            wxFprintf(stderr, "Select --model Neo|Neo2|3000 and --firmware DIR for --usb or --session.\n");
            return false;
        }
        auto frame = new Desktop;
        frame->Show();
        try {
            if(!dir.empty()) frame->Open(model, dir, session, port);
        } catch(const std::exception& e) {
            wxMessageBox(wxString::FromUTF8(e.what()), AppTitle, wxOK | wxICON_ERROR, frame);
        }
        return true;
    }
};
}
wxIMPLEMENT_APP(Application);
