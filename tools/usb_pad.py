"""USB keyboard and GBA frame monitor for Micro Retro."""
import csv
from datetime import datetime
import re
import time
import tkinter as tk
from tkinter import ttk, filedialog, messagebox

import serial
from serial.tools import list_ports

# Bit positions match rg_key_t. Send a full snapshot, including releases.
KEYS = {"Up": 0, "Right": 1, "Down": 2, "Left": 3, "BackSpace": 4,
        "Return": 5, "Escape": 6, "F1": 7, "x": 8, "z": 9, "a": 12, "s": 13}
FPS = re.compile(r"MICRO_RETRO emu_fps=([\d.]+) submitted_fps=([\d.]+) dropped=(\d+)\b")
AUDIO = re.compile(r"audio=(\w+) submit_us=([\d.]+) underruns=(\d+) discarded=(\d+) dma_blocks=(\d+)")
CSV_FIELDS = ("local_time", "emu_fps", "submitted_fps", "dropped", "audio",
              "submit_us", "underruns", "discarded", "dma_blocks")


def packet(mask):
    low, high = mask & 127, mask >> 7
    return bytes((0xfe, low, high, low ^ high ^ 0x55))


class Pad:
    def __init__(self, root):
        self.root = root
        self.link = None
        self.target = None
        self.mask = 0
        self.samples = []
        self.last_sample = self.next_send = self.retry = 0
        root.title("Micro Retro  /  USB 手柄与 GBA 帧率")
        row = ttk.Frame(root, padding=12)
        row.pack(fill="x")
        self.port = ttk.Combobox(row, width=11, state="readonly")
        self.port.pack(side="left")
        self.scan = ttk.Button(row, text="刷新", command=self.refresh)
        self.scan.pack(side="left", padx=6)
        self.button = ttk.Button(row, text="连接", command=self.toggle)
        self.button.pack(side="left")
        self.status = ttk.Label(row, text="未连接")
        self.status.pack(side="left", padx=12)
        ttk.Button(row, text="导出 CSV", command=self.export).pack(side="right")
        self.stats = tk.Label(root, bg="#112439", fg="#72efcd", pady=18,
                              font=("Microsoft YaHei UI", 15, "bold"))
        self.stats.pack(fill="x", padx=12)
        self.audio = tk.Label(root, bg="#112439", fg="#dde8f1", pady=5,
                              font=("Microsoft YaHei UI", 10))
        self.audio.pack(fill="x", padx=12)
        self.clear_stats()
        self.pad = tk.Label(root, takefocus=True, pady=14, font=("Microsoft YaHei UI", 11),
                            text="方向键移动     X → A     Z → B     A / S → L / R\n"
                                 "Enter → Start     Backspace → Select     Esc → 菜单     F1 → 选项")
        self.pad.pack(fill="x")
        self.held = ttk.Label(root, anchor="center", text="点击按键说明启用键盘")
        self.held.pack(fill="x")
        self.log = tk.Text(root, width=86, height=13, bg="#182534", fg="#dde8f1",
                           font=("Consolas", 10), state="disabled", takefocus=False)
        self.log.pack(expand=True, fill="both", padx=12, pady=12)
        for w in (self.pad, self.log, self.stats, self.audio, self.held):
            w.bind("<Button-1>", lambda e: self.pad.focus_set())
        self.pad.bind("<KeyPress>", lambda e: self.key(e, True))
        self.pad.bind("<KeyRelease>", lambda e: self.key(e, False))
        self.pad.bind("<FocusOut>", lambda e: self.release())
        self.pad.bind("<FocusIn>", lambda e: self.show_keys())
        root.protocol("WM_DELETE_WINDOW", self.quit)
        self.refresh()
        self.tick()

    def refresh(self):
        ports = sorted(list_ports.comports(), key=lambda p: (p.vid, p.pid) != (0x303a, 0x1001))
        self.port["values"] = [p.device for p in ports]
        self.port.set(ports[0].device if ports else "")

    def toggle(self):
        if self.target:
            self.target = None
            self.close()
            self.status.config(text="未连接")
        elif self.port.get():
            self.target = self.port.get()
            self.retry = 0
            self.pad.focus_set()
        for widget in (self.scan, self.port):
            widget.state(["disabled" if self.target else "!disabled"])
        self.button.config(text="断开" if self.target else "连接")

    def show_keys(self):
        names = [k.upper() for k, bit in KEYS.items() if self.mask & (1 << bit)]
        self.held.config(text=" + ".join(names) or "键盘已启用")

    def key(self, event, down):
        name = event.keysym
        bit = KEYS.get(name.lower() if len(name) == 1 else name)
        if bit is not None and self.link:
            old = self.mask
            self.mask = old | (1 << bit) if down else old & ~(1 << bit)
            if old != self.mask:
                self.show_keys()
                self.send()

    def release(self):
        self.mask = 0
        self.held.config(text="点击按键说明启用键盘")
        if self.link:
            self.send()

    def send(self):
        try:
            if self.link.write(packet(self.mask)) != 4:
                raise serial.SerialTimeoutException("short write")
            self.next_send = time.monotonic() + .05
        except OSError:
            self.close()

    def close(self):
        if self.link:
            try:
                self.link.write(packet(0))
            except OSError:
                pass
            self.link.close()
            self.link = None
        self.mask = 0
        self.clear_stats()
        self.held.config(text="键盘已暂停")
        self.retry = time.monotonic() + 1
        self.status.config(text="串口不可用，正在重连…")

    def quit(self):
        self.target = None
        self.close()
        self.root.destroy()

    def clear_stats(self):
        self.last_sample = 0
        self.stats.config(text="等待 GBA 数据   ·   游戏运行后每 5 秒采样")
        self.audio.config(text="F1 → Audio out 切换 GBA 音频输出")

    def line(self, line):
        if "MICRO_RETRO USB_PAD connected" in line:
            self.status.config(text="板端已确认手柄")
        match = FPS.search(line)
        if match:
            emu, display, dropped = match.groups()
            self.last_sample = time.monotonic()
            audio = AUDIO.search(line)
            fields = audio.groups() if audio else ("",) * 5
            self.samples.append((datetime.now().isoformat(timespec="seconds"), *match.groups(), *fields))
            label = "当前固件未报告音频数据"
            if audio:
                driver, us, under, lost, blocks = fields
                label = (f"{driver.upper()}    提交 {us} μs/帧    欠载 {under} 块    "
                         f"丢弃 {lost} 采样    DMA {blocks} 块")
            self.audio.config(text=label)
            self.stats.config(text=f"模拟 {emu} FPS     提交 {display} FPS     未提交 {dropped} 帧")
        self.log.config(state="normal")
        self.log.insert("end", line + "\n")
        self.log.delete("1.0", "end-401lines")
        self.log.see("end")
        self.log.config(state="disabled")

    def tick(self):
        now = time.monotonic()
        try:
            if self.target and not self.link and now >= self.retry:
                port = serial.Serial(baudrate=115200, timeout=0, write_timeout=.1)
                port.dtr = port.rts = False
                port.port = self.target
                port.open()
                self.link = port
                self.buffer = b""
                if self.root.focus_get() == self.pad:
                    self.show_keys()
                else:
                    self.held.config(text="点击按键说明启用键盘")
                self.status.config(text="串口已打开，等待板端确认")
                self.send()
            if self.link:
                self.buffer += self.link.read(4096)
                *lines, self.buffer = self.buffer.split(b"\n")
                self.buffer = self.buffer[-4096:]
                for raw in lines:
                    self.line(raw.decode(errors="replace").rstrip())
                if now >= self.next_send:
                    self.send()
            if self.last_sample and now - self.last_sample > 8:
                self.clear_stats()
        except OSError:
            self.close()
        self.root.after(10, self.tick)

    def export(self):
        if not self.samples:
            messagebox.showinfo("GBA", "尚未收到 GBA 帧率数据")
        else:
            path = filedialog.asksaveasfilename(defaultextension=".csv", initialfile="gba-fps.csv")
            if path:
                try:
                    with open(path, "w", newline="", encoding="utf-8-sig") as f:
                        writer = csv.writer(f)
                        writer.writerow(CSV_FIELDS)
                        writer.writerows(self.samples)
                except OSError as error:
                    messagebox.showerror("导出失败", str(error))
        self.pad.focus_set()


if __name__ == "__main__":
    window = tk.Tk()
    Pad(window)
    window.mainloop()
