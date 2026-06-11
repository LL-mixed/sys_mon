#!/usr/bin/env python3
"""sys_mon GUI — wxPython-based system monitor with system tray support."""

import wx
try:
    from wx.adv import TaskBarIcon, EVT_TASKBAR_LEFT_DOWN
except ImportError:
    from wx import TaskBarIcon, EVT_TASKBAR_LEFT_DOWN

import subprocess
import json
import threading
import os
import sys
import signal

APP_TITLE = "System Monitor"
REFRESH_INTERVAL_MS = 2000  # 2 seconds

# Dark theme colors
COLOR_BG = wx.Colour(30, 30, 30)
COLOR_PANEL = wx.Colour(40, 40, 40)
COLOR_TEXT = wx.Colour(220, 220, 220)
COLOR_DIM = wx.Colour(140, 140, 140)
COLOR_ACCENT = wx.Colour(80, 160, 255)
COLOR_GREEN = wx.Colour(80, 200, 120)
COLOR_YELLOW = wx.Colour(240, 200, 60)
COLOR_RED = wx.Colour(240, 80, 80)
COLOR_CYAN = wx.Colour(80, 200, 200)
COLOR_BORDER = wx.Colour(60, 60, 60)


def find_sys_mon():
    """Find the sys_mon binary."""
    # Try relative to script location first
    script_dir = os.path.dirname(os.path.abspath(__file__))
    project_root = os.path.dirname(os.path.dirname(script_dir))
    candidate = os.path.join(project_root, "build", "src", "cli", "sys_mon")
    if os.path.isfile(candidate) and os.access(candidate, os.X_OK):
        return candidate
    # Try PATH
    import shutil
    found = shutil.which("sys_mon")
    if found:
        return found
    return None


def collect_data(sys_mon_path):
    """Run sys_mon --json and return parsed data."""
    try:
        result = subprocess.run(
            [sys_mon_path, "--json"],
            capture_output=True, text=True, timeout=5
        )
        if result.returncode == 0:
            return json.loads(result.stdout)
    except Exception:
        pass
    return None


def format_bytes(b):
    """Format bytes to human-readable string."""
    for unit in ["B", "KB", "MB", "GB", "TB"]:
        if b < 1024:
            return f"{b:.1f} {unit}"
        b /= 1024
    return f"{b:.1f} PB"


def format_pct(val, decimals=1):
    return f"{val:.{decimals}f}%"


def temp_color(temp):
    """Return color based on temperature."""
    if temp > 80:
        return COLOR_RED
    if temp > 60:
        return COLOR_YELLOW
    return COLOR_GREEN


def pct_color(pct):
    """Return color based on percentage (0-1)."""
    if pct > 0.9:
        return COLOR_RED
    if pct > 0.7:
        return COLOR_YELLOW
    return COLOR_GREEN


class GaugePanel(wx.Panel):
    """A labeled gauge with value text."""

    def __init__(self, parent, label, color=COLOR_ACCENT):
        super().__init__(parent)
        self.SetBackgroundColour(COLOR_PANEL)
        self.label = label
        self.color = color

        self.label_ctrl = wx.StaticText(self, label=label, size=(55, -1))
        self.label_ctrl.SetForegroundColour(COLOR_TEXT)
        self.label_ctrl.SetFont(wx.Font(9, wx.FONTFAMILY_DEFAULT, wx.FONTSTYLE_NORMAL, wx.FONTWEIGHT_NORMAL))

        self.gauge = wx.Gauge(self, range=100, size=(-1, 16))
        self.gauge.SetBackgroundColour(wx.Colour(20, 20, 20))

        self.value_ctrl = wx.StaticText(self, label="", size=(80, -1), style=wx.ALIGN_RIGHT)
        self.value_ctrl.SetForegroundColour(COLOR_TEXT)
        self.value_ctrl.SetFont(wx.Font(9, wx.FONTFAMILY_DEFAULT, wx.FONTSTYLE_NORMAL, wx.FONTWEIGHT_NORMAL))

        sizer = wx.BoxSizer(wx.HORIZONTAL)
        sizer.Add(self.label_ctrl, 0, wx.ALIGN_CENTER_VERTICAL | wx.RIGHT, 6)
        sizer.Add(self.gauge, 1, wx.ALIGN_CENTER_VERTICAL | wx.RIGHT, 6)
        sizer.Add(self.value_ctrl, 0, wx.ALIGN_CENTER_VERTICAL)
        self.SetSizer(sizer)

    def update(self, value_text, pct, color=None):
        self.value_ctrl.SetLabel(value_text)
        self.gauge.SetValue(int(min(pct * 100, 100)))
        c = color or self.color
        self.value_ctrl.SetForegroundColour(c)


class SectionPanel(wx.Panel):
    """A bordered section with title."""

    def __init__(self, parent, title):
        super().__init__(parent, style=wx.BORDER_SIMPLE)
        self.SetBackgroundColour(COLOR_PANEL)

        self.title = wx.StaticText(self, label=f" {title}")
        self.title.SetForegroundColour(COLOR_ACCENT)
        self.title.SetFont(wx.Font(10, wx.FONTFAMILY_DEFAULT, wx.FONTSTYLE_NORMAL, wx.FONTWEIGHT_BOLD))

        self.content = wx.Panel(self)
        self.content.SetBackgroundColour(COLOR_PANEL)
        self.content_sizer = wx.BoxSizer(wx.VERTICAL)
        self.content.SetSizer(self.content_sizer)

        sizer = wx.BoxSizer(wx.VERTICAL)
        sizer.Add(self.title, 0, wx.BOTTOM, 4)
        sizer.Add(self.content, 1, wx.EXPAND)
        self.SetSizer(sizer)


class SysMonFrame(wx.Frame):
    def __init__(self, sys_mon_path):
        super().__init__(parent=None, title=APP_TITLE, size=(780, 620))
        self.sys_mon_path = sys_mon_path
        self.data = None
        self.static_data = None  # cached hardware static info

        self.SetBackgroundColour(COLOR_BG)
        self.SetMinSize((640, 480))

        self._build_ui()
        self._create_tray()

        # Initial collection
        self._refresh_data()

        # Periodic refresh timer
        self.timer = wx.Timer(self)
        self.Bind(wx.EVT_TIMER, self._on_timer, self.timer)
        self.timer.Start(REFRESH_INTERVAL_MS)

        self.Bind(wx.EVT_CLOSE, self._on_close)

        # Center and show
        self.Centre()

    def _build_ui(self):
        panel = wx.Panel(self)
        panel.SetBackgroundColour(COLOR_BG)

        # Title bar
        title_text = wx.StaticText(panel, label=f"  {APP_TITLE}")
        title_text.SetForegroundColour(COLOR_ACCENT)
        title_text.SetFont(wx.Font(14, wx.FONTFAMILY_DEFAULT, wx.FONTSTYLE_NORMAL, wx.FONTWEIGHT_BOLD))
        title_text.SetBackgroundColour(wx.Colour(25, 25, 25))

        self.refresh_label = wx.StaticText(panel, label="")
        self.refresh_label.SetForegroundColour(COLOR_DIM)
        self.refresh_label.SetFont(wx.Font(8, wx.FONTFAMILY_DEFAULT, wx.FONTSTYLE_NORMAL, wx.FONTWEIGHT_NORMAL))
        self.refresh_label.SetBackgroundColour(wx.Colour(25, 25, 25))

        title_bar = wx.BoxSizer(wx.HORIZONTAL)
        title_bar.Add(title_text, 1, wx.ALIGN_CENTER_VERTICAL | wx.LEFT, 4)
        title_bar.Add(self.refresh_label, 0, wx.ALIGN_CENTER_VERTICAL | wx.RIGHT, 8)

        # === Left Column: Hardware ===
        self.cpu_section = SectionPanel(panel, "CPU")
        self.cpu_model = wx.StaticText(self.cpu_section.content, label="")
        self.cpu_model.SetForegroundColour(COLOR_TEXT)
        self.cpu_model.SetFont(wx.Font(9, wx.FONTFAMILY_DEFAULT, wx.FONTSTYLE_NORMAL, wx.FONTWEIGHT_BOLD))
        self.cpu_model.SetBackgroundColour(COLOR_PANEL)
        self.cpu_cores = wx.StaticText(self.cpu_section.content, label="")
        self.cpu_cores.SetForegroundColour(COLOR_DIM)
        self.cpu_cores.SetBackgroundColour(COLOR_PANEL)
        self.cpu_temp_gauge = GaugePanel(self.cpu_section.content, "Temp", COLOR_GREEN)
        self.cpu_section.content_sizer.Add(self.cpu_model, 0, wx.ALL, 2)
        self.cpu_section.content_sizer.Add(self.cpu_cores, 0, wx.LEFT | wx.BOTTOM, 2)
        self.cpu_section.content_sizer.Add(self.cpu_temp_gauge, 0, wx.EXPAND | wx.ALL, 2)

        self.mem_section = SectionPanel(panel, "Memory")
        self.mem_usage_text = wx.StaticText(self.mem_section.content, label="")
        self.mem_usage_text.SetForegroundColour(COLOR_TEXT)
        self.mem_usage_text.SetFont(wx.Font(9, wx.FONTFAMILY_DEFAULT, wx.FONTSTYLE_NORMAL, wx.FONTWEIGHT_BOLD))
        self.mem_usage_text.SetBackgroundColour(COLOR_PANEL)
        self.mem_gauge = GaugePanel(self.mem_section.content, "Used", COLOR_CYAN)
        self.mem_section.content_sizer.Add(self.mem_usage_text, 0, wx.ALL, 2)
        self.mem_section.content_sizer.Add(self.mem_gauge, 0, wx.EXPAND | wx.ALL, 2)

        self.gpu_section = SectionPanel(panel, "GPU")
        self.gpu_content_panel = wx.Panel(self.gpu_section.content)
        self.gpu_content_panel.SetBackgroundColour(COLOR_PANEL)
        self.gpu_content_sizer = wx.BoxSizer(wx.VERTICAL)
        self.gpu_content_panel.SetSizer(self.gpu_content_sizer)
        self.gpu_section.content_sizer.Add(self.gpu_content_panel, 1, wx.EXPAND)

        self.disk_section = SectionPanel(panel, "Disks")
        self.disk_text = wx.StaticText(self.disk_section.content, label="")
        self.disk_text.SetForegroundColour(COLOR_DIM)
        self.disk_text.SetBackgroundColour(COLOR_PANEL)
        self.disk_section.content_sizer.Add(self.disk_text, 1, wx.ALL | wx.EXPAND, 2)

        self.battery_section = SectionPanel(panel, "Battery")
        self.battery_gauge = GaugePanel(self.battery_section.content, "Bat", COLOR_GREEN)
        self.battery_state = wx.StaticText(self.battery_section.content, label="")
        self.battery_state.SetForegroundColour(COLOR_DIM)
        self.battery_state.SetBackgroundColour(COLOR_PANEL)
        self.battery_section.content_sizer.Add(self.battery_gauge, 0, wx.EXPAND | wx.ALL, 2)
        self.battery_section.content_sizer.Add(self.battery_state, 0, wx.LEFT | wx.BOTTOM, 2)

        self.fan_section = SectionPanel(panel, "Fans")
        self.fan_text = wx.StaticText(self.fan_section.content, label="")
        self.fan_text.SetForegroundColour(COLOR_DIM)
        self.fan_text.SetBackgroundColour(COLOR_PANEL)
        self.fan_section.content_sizer.Add(self.fan_text, 1, wx.ALL | wx.EXPAND, 2)

        left_col = wx.BoxSizer(wx.VERTICAL)
        left_col.Add(self.cpu_section, 0, wx.EXPAND | wx.BOTTOM, 6)
        left_col.Add(self.mem_section, 0, wx.EXPAND | wx.BOTTOM, 6)
        left_col.Add(self.gpu_section, 0, wx.EXPAND | wx.BOTTOM, 6)
        left_col.Add(self.disk_section, 0, wx.EXPAND | wx.BOTTOM, 6)
        left_col.Add(self.battery_section, 0, wx.EXPAND | wx.BOTTOM, 6)
        left_col.Add(self.fan_section, 0, wx.EXPAND)

        # === Right Column: System ===
        self.load_section = SectionPanel(panel, "Load Average")
        self.load_text = wx.StaticText(self.load_section.content, label="")
        self.load_text.SetForegroundColour(COLOR_TEXT)
        self.load_text.SetFont(wx.Font(11, wx.FONTFAMILY_MODERN, wx.FONTSTYLE_NORMAL, wx.FONTWEIGHT_BOLD))
        self.load_text.SetBackgroundColour(COLOR_PANEL)
        self.load_section.content_sizer.Add(self.load_text, 1, wx.ALL | wx.EXPAND, 4)

        self.proc_section = SectionPanel(panel, "Top Processes")
        self.proc_list = wx.ListCtrl(
            self.proc_section.content,
            style=wx.LC_REPORT | wx.LC_SINGLE_SEL | wx.BORDER_NONE
        )
        self.proc_list.SetBackgroundColour(COLOR_PANEL)
        self.proc_list.SetForegroundColour(COLOR_TEXT)
        self.proc_list.SetFont(wx.Font(9, wx.FONTFAMILY_MODERN, wx.FONTSTYLE_NORMAL, wx.FONTWEIGHT_NORMAL))
        self.proc_list.InsertColumn(0, "PID", width=60)
        self.proc_list.InsertColumn(1, "CPU%", width=65)
        self.proc_list.InsertColumn(2, "MEM%", width=65)
        self.proc_list.InsertColumn(3, "Name", width=120)
        self.proc_section.content_sizer.Add(self.proc_list, 1, wx.EXPAND | wx.ALL, 2)

        self.net_section = SectionPanel(panel, "Network")
        self.net_list = wx.ListCtrl(
            self.net_section.content,
            style=wx.LC_REPORT | wx.LC_SINGLE_SEL | wx.BORDER_NONE
        )
        self.net_list.SetBackgroundColour(COLOR_PANEL)
        self.net_list.SetForegroundColour(COLOR_TEXT)
        self.net_list.SetFont(wx.Font(9, wx.FONTFAMILY_MODERN, wx.FONTSTYLE_NORMAL, wx.FONTWEIGHT_NORMAL))
        self.net_list.InsertColumn(0, "Interface", width=90)
        self.net_list.InsertColumn(1, "RX", width=100)
        self.net_list.InsertColumn(2, "TX", width=100)
        self.net_section.content_sizer.Add(self.net_list, 1, wx.EXPAND | wx.ALL, 2)

        self.ports_section = SectionPanel(panel, "Ports")
        self.ports_list = wx.ListCtrl(
            self.ports_section.content,
            style=wx.LC_REPORT | wx.LC_SINGLE_SEL | wx.BORDER_NONE
        )
        self.ports_list.SetBackgroundColour(COLOR_PANEL)
        self.ports_list.SetForegroundColour(COLOR_TEXT)
        self.ports_list.SetFont(wx.Font(9, wx.FONTFAMILY_MODERN, wx.FONTSTYLE_NORMAL, wx.FONTWEIGHT_NORMAL))
        self.ports_list.InsertColumn(0, "Port", width=60)
        self.ports_list.InsertColumn(1, "Proto", width=55)
        self.ports_list.InsertColumn(2, "State", width=90)
        self.ports_list.InsertColumn(3, "Process", width=120)
        self.ports_section.content_sizer.Add(self.ports_list, 1, wx.EXPAND | wx.ALL, 2)

        right_col = wx.BoxSizer(wx.VERTICAL)
        right_col.Add(self.load_section, 0, wx.EXPAND | wx.BOTTOM, 6)
        right_col.Add(self.proc_section, 1, wx.EXPAND | wx.BOTTOM, 6)
        right_col.Add(self.net_section, 1, wx.EXPAND | wx.BOTTOM, 6)
        right_col.Add(self.ports_section, 1, wx.EXPAND)

        content = wx.BoxSizer(wx.HORIZONTAL)
        content.Add(left_col, 1, wx.EXPAND | wx.RIGHT, 6)
        content.Add(right_col, 1, wx.EXPAND)

        root = wx.BoxSizer(wx.VERTICAL)
        root.Add(title_bar, 0, wx.EXPAND)
        root.Add(content, 1, wx.EXPAND | wx.ALL, 6)

        panel.SetSizer(root)

    def _create_tray(self):
        self.tray = SysMonTaskBarIcon(self)

    def _on_timer(self, event):
        self._refresh_data()

    def _refresh_data(self):
        def worker():
            data = collect_data(self.sys_mon_path)
            if data:
                wx.CallAfter(self._update_ui, data)

        t = threading.Thread(target=worker, daemon=True)
        t.start()

    def _update_ui(self, data):
        self.data = data

        hw = data.get("hardware_static", {})
        status = data.get("hardware_status", {})
        live = data.get("system_live", {})

        # CPU
        cpu = hw.get("cpu", {})
        self.cpu_model.SetLabel(f" {cpu.get('model', 'Unknown')}")
        cores = cpu.get("cores", 0)
        threads = cpu.get("threads", 0)
        self.cpu_cores.SetLabel(f"  {cores}C/{threads}T")

        cpu_temp = status.get("cpu_temp")
        if cpu_temp:
            t = cpu_temp.get("current", 0)
            tc = temp_color(t)
            threshold = cpu_temp.get("max_threshold", 100)
            ratio = t / threshold if threshold > 0 else t / 100
            self.cpu_temp_gauge.update(f"{t:.0f} C", min(ratio, 1.0), tc)
        else:
            self.cpu_temp_gauge.update("N/A", 0)

        # Memory
        mem_total = hw.get("memory", {}).get("total_bytes", 0)
        mem_used = live.get("memory", {}).get("used_bytes", 0)
        mem_cached = live.get("memory", {}).get("cached_bytes", 0)
        self.mem_usage_text.SetLabel(
            f" {format_bytes(mem_used)} / {format_bytes(mem_total)}"
        )
        if mem_total > 0:
            pct = mem_used / mem_total
            self.mem_gauge.update(format_pct(pct * 100, 0), pct, pct_color(pct))

        # GPU
        self._update_gpus(hw, status)

        # Disks
        disks = hw.get("disks", [])
        if disks:
            lines = []
            for d in disks:
                cap = format_bytes(d.get("capacity_bytes", 0))
                dtype = d.get("type", "")
                line = f" {d.get('device', '?')}  {cap}"
                if dtype:
                    line += f"  [{dtype}]"
                lines.append(line)
            self.disk_text.SetLabel("\n".join(lines))
            self.disk_section.Show()
        else:
            self.disk_section.Hide()

        # Battery
        battery = status.get("battery")
        if battery:
            pct = battery.get("percent", 0)
            state = battery.get("state", "")
            bc = COLOR_RED if pct < 20 else COLOR_YELLOW if pct < 50 else COLOR_GREEN
            self.battery_gauge.update(f"{pct:.0f}%  {state}", pct / 100, bc)
            self.battery_state.SetLabel(f"  {state}")
            self.battery_section.Show()
        else:
            self.battery_section.Hide()

        # Fans
        fans = status.get("fans", [])
        if fans:
            lines = []
            for f in fans:
                label = f.get("label", "Fan")
                rpm = f.get("rpm", 0)
                color_name = "RED" if rpm > 3000 else "YLW" if rpm > 1500 else "GRN"
                lines.append(f" {label:<14s} {rpm:>5d} RPM")
            self.fan_text.SetLabel("\n".join(lines))
            self.fan_section.Show()
        else:
            self.fan_section.Hide()

        # Load
        load = live.get("load", {})
        self.load_text.SetLabel(
            f"  {load.get('avg_1m', 0):.2f}    {load.get('avg_5m', 0):.2f}    {load.get('avg_15m', 0):.2f}"
        )

        # Top processes
        procs = live.get("top_processes", [])
        self.proc_list.DeleteAllItems()
        for p in procs[:10]:
            idx = self.proc_list.InsertItem(self.proc_list.GetItemCount(), str(p.get("pid", "")))
            self.proc_list.SetItem(idx, 1, f"{p.get('cpu_pct', 0):.1f}%")
            self.proc_list.SetItem(idx, 2, f"{p.get('mem_pct', 0):.1f}%")
            self.proc_list.SetItem(idx, 3, p.get("name", "")[:16])

        # Network
        nets = live.get("net_interfaces", [])
        self.net_list.DeleteAllItems()
        for n in nets:
            idx = self.net_list.InsertItem(self.net_list.GetItemCount(), n.get("name", ""))
            self.net_list.SetItem(idx, 1, format_bytes(n.get("rx_bytes", 0)))
            self.net_list.SetItem(idx, 2, format_bytes(n.get("tx_bytes", 0)))

        # Ports
        ports = live.get("ports", [])
        self.ports_list.DeleteAllItems()
        for p in ports:
            idx = self.ports_list.InsertItem(self.ports_list.GetItemCount(), str(p.get("port", "")))
            self.ports_list.SetItem(idx, 1, p.get("protocol", ""))
            self.ports_list.SetItem(idx, 2, p.get("state", ""))
            self.ports_list.SetItem(idx, 3, p.get("process_name", ""))

        # Refresh time
        import time
        self.refresh_label.SetLabel(time.strftime("%H:%M:%S"))

        # Update tray menu data
        self.tray.update_data(data)

        self.Layout()

    def _update_gpus(self, hw, status):
        # Clear previous GPU widgets
        for child in self.gpu_content_panel.GetChildren():
            child.Destroy()
        self.gpu_content_sizer.Clear()

        gpus_info = hw.get("gpus", [])
        gpus_status = status.get("gpus", [])

        if not gpus_info:
            self.gpu_section.Hide()
            return

        for i, gi in enumerate(gpus_info):
            model = wx.StaticText(self.gpu_content_panel, label=f" {gi.get('model', 'GPU')}")
            model.SetForegroundColour(COLOR_TEXT)
            model.SetFont(wx.Font(9, wx.FONTFAMILY_DEFAULT, wx.FONTSTYLE_NORMAL, wx.FONTWEIGHT_BOLD))
            model.SetBackgroundColour(COLOR_PANEL)
            self.gpu_content_sizer.Add(model, 0, wx.ALL, 1)

            if i < len(gpus_status):
                gs = gpus_status[i]
                gpu_util = GaugePanel(self.gpu_content_panel, "GPU", COLOR_GREEN)
                gpu_util.update(format_pct(gs.get("gpu_util_pct", 0)), gs.get("gpu_util_pct", 0) / 100)
                self.gpu_content_sizer.Add(gpu_util, 0, wx.EXPAND | wx.ALL, 1)

                mem_util = GaugePanel(self.gpu_content_panel, "Mem", COLOR_CYAN)
                vram_used = gs.get("vram_used_bytes", 0)
                vram_total = gi.get("vram_bytes", 1)
                mem_pct = vram_used / vram_total if vram_total > 0 else 0
                mem_util.update(
                    f"{format_bytes(vram_used)}/{format_bytes(vram_total)}",
                    mem_pct, pct_color(mem_pct)
                )
                self.gpu_content_sizer.Add(mem_util, 0, wx.EXPAND | wx.ALL, 1)

                temp = gs.get("temperature", 0)
                temp_text = wx.StaticText(self.gpu_content_panel, label=f"  {temp:.0f} C")
                temp_text.SetForegroundColour(temp_color(temp))
                temp_text.SetBackgroundColour(COLOR_PANEL)
                self.gpu_content_sizer.Add(temp_text, 0, wx.LEFT | wx.BOTTOM, 1)

        self.gpu_section.Show()
        self.gpu_content_panel.Layout()

    def _on_close(self, event):
        self.timer.Stop()
        if self.tray:
            self.tray.RemoveIcon()
            self.tray.Destroy()
        self.Destroy()

    def quit_app(self):
        """Called from tray menu to fully exit."""
        self.timer.Stop()
        if self.tray:
            self.tray.RemoveIcon()
            self.tray.Destroy()
        self.Destroy()
        wx.GetApp().ExitMainLoop()


class SysMonTaskBarIcon(TaskBarIcon):
    def __init__(self, frame):
        super().__init__()
        self.frame = frame
        self.data = None

        # Create a simple icon (16x16 colored square with "S")
        bmp = wx.Bitmap(16, 16)
        dc = wx.MemoryDC(bmp)
        dc.SetBackground(wx.Brush(wx.Colour(60, 140, 220)))
        dc.Clear()
        dc.SetTextForeground(wx.WHITE)
        font = wx.Font(10, wx.FONTFAMILY_DEFAULT, wx.FONTSTYLE_NORMAL, wx.FONTWEIGHT_BOLD)
        dc.SetFont(font)
        dc.DrawText("S", 3, 0)
        dc.SelectObject(wx.NullBitmap)
        icon = wx.Icon(bmp)
        self.SetIcon(icon, APP_TITLE)

        self.Bind(EVT_TASKBAR_LEFT_DOWN, self.on_left_click)

    def update_data(self, data):
        self.data = data
        # Update tooltip with summary
        if not data:
            return
        status = data.get("hardware_status", {})
        live = data.get("system_live", {})
        hw = data.get("hardware_static", {})

        parts = []
        cpu_temp = status.get("cpu_temp")
        if cpu_temp:
            parts.append(f"CPU {cpu_temp.get('current', 0):.0f}C")

        mem_total = hw.get("memory", {}).get("total_bytes", 0)
        mem_used = live.get("memory", {}).get("used_bytes", 0)
        if mem_total > 0:
            parts.append(f"Mem {mem_used * 100 // mem_total}%")

        gpus = status.get("gpus", [])
        if gpus:
            parts.append(f"GPU {gpus[0].get('temperature', 0):.0f}C")

        load = live.get("load", {})
        parts.append(f"Load {load.get('avg_1m', 0):.2f}")

        self.SetIcon(self.GetIcon(), " | ".join(parts) if parts else APP_TITLE)

    def CreatePopupMenu(self):
        menu = wx.Menu()

        show_item = menu.Append(wx.ID_ANY, "Show Window")
        self.Bind(wx.EVT_MENU, self.on_show_window, show_item)

        menu.AppendSeparator()

        # Add live metrics to menu
        if self.data:
            status = self.data.get("hardware_status", {})
            live = self.data.get("system_live", {})
            hw = self.data.get("hardware_static", {})

            cpu_temp = status.get("cpu_temp")
            if cpu_temp:
                item = menu.Append(wx.ID_ANY, f"  CPU: {cpu_temp.get('current', 0):.0f} C")
                item.Enable(False)

            mem_total = hw.get("memory", {}).get("total_bytes", 0)
            mem_used = live.get("memory", {}).get("used_bytes", 0)
            if mem_total > 0:
                pct = mem_used * 100 / mem_total
                item = menu.Append(wx.ID_ANY, f"  Mem: {format_bytes(mem_used)} / {format_bytes(mem_total)} ({pct:.0f}%)")
                item.Enable(False)

            for gi, gs in zip(hw.get("gpus", []), status.get("gpus", [])):
                item = menu.Append(wx.ID_ANY,
                    f"  GPU: {gs.get('temperature', 0):.0f} C  Util: {gs.get('gpu_util_pct', 0):.0f}%")
                item.Enable(False)

            battery = status.get("battery")
            if battery:
                item = menu.Append(wx.ID_ANY,
                    f"  Battery: {battery.get('percent', 0):.0f}% ({battery.get('state', '')})")
                item.Enable(False)

            fans = status.get("fans", [])
            for f in fans:
                label = f.get("label", "Fan")
                rpm = f.get("rpm", 0)
                item = menu.Append(wx.ID_ANY, f"  {label}: {rpm} RPM")
                item.Enable(False)

            load = live.get("load", {})
            item = menu.Append(wx.ID_ANY,
                f"  Load: {load.get('avg_1m', 0):.2f} / {load.get('avg_5m', 0):.2f} / {load.get('avg_15m', 0):.2f}")
            item.Enable(False)

            menu.AppendSeparator()

        refresh_item = menu.Append(wx.ID_ANY, "Refresh")
        self.Bind(wx.EVT_MENU, self.on_refresh, refresh_item)

        menu.AppendSeparator()

        exit_item = menu.Append(wx.ID_EXIT, "Exit")
        self.Bind(wx.EVT_MENU, self.on_exit, exit_item)

        return menu

    def on_left_click(self, event):
        if self.frame.IsShown():
            self.frame.Hide()
        else:
            self.frame.Show()
            self.frame.Raise()

    def on_show_window(self, event):
        self.frame.Show()
        self.frame.Raise()

    def on_refresh(self, event):
        self.frame._refresh_data()

    def on_exit(self, event):
        self.frame.quit_app()


def main():
    sys_mon_path = find_sys_mon()
    if not sys_mon_path:
        print("Error: sys_mon binary not found.", file=sys.stderr)
        print("Build the project first: cmake --build build", file=sys.stderr)
        sys.exit(1)

    app = wx.App(False)
    frame = SysMonFrame(sys_mon_path)

    # Handle SIGINT (Ctrl+C) for clean exit
    signal.signal(signal.SIGINT, lambda s, f: wx.CallAfter(frame.quit_app))

    app.MainLoop()


if __name__ == "__main__":
    main()
