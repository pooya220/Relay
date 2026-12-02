"""Maxa Relay Service Studio — Windows bench GUI; no automatic device writes."""
from __future__ import annotations
import datetime
import pathlib
import queue
import subprocess
import sys
import threading
import tkinter as tk
from tkinter import filedialog, messagebox, ttk
from urllib.request import urlopen

from core import APP_START, FLASH_START, programmer_cli, inspect_firmware, parse_mxa, read_command, flash_command, connect_args

try:
    import serial
    from serial.tools import list_ports
except ImportError:
    serial = None
    list_ports = None

BG = '#efeff2'; PANEL = '#ffffff'; FIELD = '#f6f9fc'; FG = '#0d223d'
MUTED = '#74869a'; ACCENT = '#41b6e6'; BLUE = '#0d223d'; WARNING = '#a87538'

class Studio(tk.Tk):
    def __init__(self):
        super().__init__()
        self.title('MAXA  |  Relay Service Studio 2.2  —  BENCH')
        self.geometry('1160x790'); self.minsize(940, 670); self.configure(bg=BG)
        self.cli = tk.StringVar(value=programmer_cli())
        self.mode = tk.StringVar(value='ST-LINK / SWD')
        self.port = tk.StringVar(value='COM3'); self.baud = tk.StringVar(value='115200')
        self.host = tk.StringVar(value='192.168.1.100'); self.source = tk.StringVar()
        self.addr = tk.StringVar(value=hex(APP_START)); self.backup = tk.StringVar()
        self.protect = tk.BooleanVar(value=False); self.busy=False
        self.serial_dev = None; self.messages = queue.Queue(); self._build()
        self.after(75, self._drain); self.protocol('WM_DELETE_WINDOW', self._close)

    def _label(self, parent, text, size=11, color=FG, weight='normal'):
        return tk.Label(parent, text=text, font=('Segoe UI',size,weight),fg=color,bg=parent['bg'],anchor='w',justify='left')

    def _entry(self, parent, var, width=48):
        return tk.Entry(parent,textvariable=var,width=width,font=('Consolas',11),fg=FG,bg=FIELD,insertbackground=FG,relief='flat',bd=8)

    def _button(self,parent,text,func,color=BLUE):
        return tk.Button(parent,text=text,command=func,bg=color,fg=(FG if color == PANEL else '#FFFFFF'),activebackground=ACCENT,activeforeground='#0d223d',bd=0,padx=18,pady=10,font=('Segoe UI',10,'bold'),cursor='hand2')

    def _row(self, parent, *widgets):
        f=tk.Frame(parent,bg=PANEL);f.pack(fill='x',pady=7)
        for w in widgets:w.pack(in_=f,side='left',padx=(0,12))
        return f

    def _card(self,parent,title,sub=''):
        f=tk.Frame(parent,bg=PANEL,padx=22,pady=20,highlightbackground='#dfe6ef',highlightthickness=1);f.pack(fill='x',pady=(0,15))
        self._label(f,title,15,FG,'bold').pack(anchor='w',pady=(0,4))
        if sub:self._label(f,sub,10,MUTED).pack(anchor='w',pady=(0,14))
        return f

    def _build(self):
        hdr=tk.Frame(self,bg='#ffffff',padx=28,pady=18);hdr.pack(fill='x')
        tk.Label(hdr,text='MAXA',font=('Segoe UI',25,'bold'),fg='#0d223d',bg='#ffffff').pack(side='left')
        tk.Label(hdr,text=' / RELAY SERVICE STUDIO',font=('Segoe UI',13,'bold'),fg='#5a798d',bg='#ffffff').pack(side='left',padx=9)
        tk.Label(hdr,text='v2.2  •  LOCAL BENCH  •  NO AUTOMATIC WRITES',font=('Consolas',10),fg='#188db6',bg='#ffffff').pack(side='right')
        hero=tk.Frame(self,bg='#0d223d',padx=28,pady=16);hero.pack(fill='x',padx=22,pady=(14,12))
        tk.Label(hero,text='MAXA  /  DEVICE SERVICE CENTER',font=('Segoe UI',14,'bold'),fg='#ffffff',bg='#0d223d').pack(side='left')
        tk.Label(hero,text='RELAY 1: UNKNOWN   •   RELAY 2: UNKNOWN   •   STM32F103 + W5500',font=('Consolas',10),fg='#80d7f0',bg='#0d223d').pack(side='right')
        self.tabs=ttk.Notebook(self);s=ttk.Style(self);s.theme_use('clam')
        s.configure('TNotebook',background=BG,borderwidth=0)
        s.configure('TNotebook.Tab',background='#e4edf4',foreground='#546c80',padding=(24,12),font=('Segoe UI',10,'bold'))
        s.map('TNotebook.Tab',background=[('selected','#0d223d')],foreground=[('selected','#FFFFFF')])
        self.tabs.pack(fill='both',expand=True,padx=22)
        self._tab_programmer();self._tab_serial();self._tab_firmware();self._tab_network()
        log_box=tk.Frame(self,bg=BG,padx=22,pady=13);log_box.pack(fill='both',expand=False)
        top=tk.Frame(log_box,bg=BG);top.pack(fill='x')
        self._label(top,'LIVE ACTIVITY  /  REPORT & AUDIT LOG',10,FG,'bold').pack(side='left')
        self._button(top,'Export log',self._export,PANEL).pack(side='right')
        self.log=tk.Text(log_box,height=8,bg='#0d223d',fg='#c7eaf7',insertbackground=FG,relief='flat',font=('Consolas',10),state='disabled',wrap='word')
        self.log.pack(fill='both',expand=True,pady=(8,0));self._note('Studio ready. Hardware operations require explicit confirmation.')

    def _tab(self,name):
        wrapper=tk.Frame(self.tabs,bg=BG,padx=16,pady=16);self.tabs.add(wrapper,text=name)
        canvas=tk.Canvas(wrapper,bg=BG,highlightthickness=0);scroll=ttk.Scrollbar(wrapper,orient='vertical',command=canvas.yview)
        body=tk.Frame(canvas,bg=BG);window=canvas.create_window(0,0,window=body,anchor='nw')
        body.bind('<Configure>',lambda e:canvas.configure(scrollregion=canvas.bbox('all')))
        canvas.bind('<Configure>',lambda e:canvas.itemconfigure(window,width=e.width))
        canvas.configure(yscrollcommand=scroll.set);canvas.pack(side='left',fill='both',expand=True);scroll.pack(side='right',fill='y')
        return body

    def _tab_programmer(self):
        p=self._tab('ST-LINK / UART  •  DEVICE')
        c=self._card(p,'Connection setup','STM32CubeProgrammer CLI is required. SWD: ST-Link connected; UART ROM bootloader: BOOT0=1 + reset.')
        self._label(c,'STM32_Programmer_CLI.exe  •  required for programming',10,MUTED).pack(anchor='w')
        f=tk.Frame(c,bg=PANEL);f.pack(fill='x',pady=7)
        self._entry(f,self.cli,75).pack(side='left',fill='x',expand=True,padx=(0,10));self._button(f,'Browse',self._browse_cli).pack(side='left')
        f=tk.Frame(c,bg=PANEL);f.pack(fill='x',pady=7)
        modes=ttk.Combobox(f,textvariable=self.mode,values=['ST-LINK / SWD','UART (ROM bootloader)'],state='readonly',width=24)
        modes.pack(side='left',padx=(0,12));self._entry(f,self.port,10).pack(side='left',padx=(0,12))
        ttk.Combobox(f,textvariable=self.baud,values=['9600','19200','38400','57600','115200'],state='readonly',width=10).pack(side='left',padx=(0,12))
        self._button(f,'Probe device',self._probe,ACCENT).pack(side='left')
        c=self._card(p,'Read-only backup','Back up all internal flash before modifying the device. Read uses STM32CubeProgrammer --upload.')
        f=tk.Frame(c,bg=PANEL);f.pack(fill='x')
        self._entry(f,self.backup,70).pack(side='left',fill='x',expand=True,padx=(0,10));self._button(f,'Save as...',self._choose_backup).pack(side='left')
        f=tk.Frame(c,bg=PANEL);f.pack(fill='x',pady=(10,0))
        self._button(f,'Backup flash 128 KiB',self._do_backup,ACCENT).pack(side='left',padx=(0,10))
        self._button(f,'Read option bytes (report only)',self._option_bytes,PANEL).pack(side='left')
        c=self._card(p,'Program firmware — guarded','Experimental OTA app must be linked for 0x08004000. Do NOT write a default 0x08000000 binary to an OTA app slot.')
        f=tk.Frame(c,bg=PANEL);f.pack(fill='x')
        self._entry(f,self.source,70).pack(side='left',fill='x',expand=True,padx=(0,10));self._button(f,'Select .bin',self._choose_firmware).pack(side='left')
        f=tk.Frame(c,bg=PANEL);f.pack(fill='x',pady=10)
        self._label(f,'Write address:',10,MUTED).pack(side='left',padx=(0,12));self._entry(f,self.addr,22).pack(side='left')
        tk.Checkbutton(c,text='I have backed up flash, confirmed the board/linker layout, and disconnected relay loads.',variable=self.protect,fg=WARNING,bg=PANEL,selectcolor=FIELD,activebackground=PANEL,activeforeground=WARNING,font=('Segoe UI',10)).pack(anchor='w',pady=8)
        self._button(c,'Verify binary first',self._inspect).pack(anchor='w',side='left',padx=(0,12))
        self._button(c,'PROGRAM + VERIFY (manual)',self._program,'#AF594D').pack(anchor='w',side='left')

    def _tab_serial(self):
        p=self._tab('UART  •  TERMINAL')
        c=self._card(p,'Serial terminal','Use the firmware debug UART, not the ROM bootloader session. Install pyserial via setup.bat.')
        self._label(c,'UART is a basic serial console; it does not invent an application upload protocol.',10,MUTED).pack(anchor='w')
        f=tk.Frame(c,bg=PANEL);f.pack(fill='x',pady=12)
        self._entry(f,self.port,10).pack(side='left',padx=(0,10));self._entry(f,self.baud,12).pack(side='left',padx=(0,10))
        self._button(f,'Scan ports',self._ports,PANEL).pack(side='left',padx=(0,10));self._button(f,'Connect / Disconnect',self._toggle_serial,ACCENT).pack(side='left')
        self.serial_input=tk.StringVar();self._entry(c,self.serial_input,65).pack(fill='x',pady=8)
        self._button(c,'Send line (CRLF)',self._send_serial).pack(anchor='w')

    def _tab_firmware(self):
        p=self._tab('FIRMWARE  •  LAB')
        c=self._card(p,'Offline image analysis','Inspect .bin vector table, checksum, and size; inspect .mxa header / CRC without modifying devices.')
        self._button(c,'Inspect selected .bin or .mxa',self._inspect,ACCENT).pack(anchor='w')
        c=self._card(p,'OTA packer workflow','The experimental OTA source already includes ota/tools/pack.py. No HTTP OTA endpoint is present in the production firmware.')
        self._label(c,'Example: python ota/tools/pack.py pack app.bin app.mxa --version 2',11,MUTED).pack(anchor='w')
        self._label(c,'Validate vector relocation to 0x08004000 and confirm board/W25Q64 before provisioning.',10,WARNING).pack(anchor='w',pady=8)
        self._button(c,'Choose firmware for analysis',self._choose_firmware).pack(anchor='w')

    def _tab_network(self):
        p=self._tab('NETWORK  •  DIAGNOSTICS')
        c=self._card(p,'Read-only network diagnostics','HTTP GET only. Relay commands are deliberately not issued by this diagnostic tool.')
        self._label(c,'Controller IP (local trusted network)',10,MUTED).pack(anchor='w')
        self._entry(c,self.host,40).pack(anchor='w',pady=8)
        self._button(c,'GET / (read-only)',lambda:self._network('/'),ACCENT).pack(side='left',padx=(0,10))
        self._button(c,'GET /status (may not exist)',lambda:self._network('/status')).pack(side='left')

    def _note(self,msg):
        stamp=datetime.datetime.now().strftime('%H:%M:%S');self.messages.put(f'[{stamp}] {msg}')

    def _drain(self):
        while not self.messages.empty():
            s=self.messages.get_nowait()
            self.log.config(state='normal');self.log.insert('end',s+'\n');self.log.see('end');self.log.config(state='disabled')
        self.after(75,self._drain)

    def _run(self,cmd):
        if self.busy:return messagebox.showwarning('Busy','A task is already running.')
        self.busy=True;self._note('RUN: '+subprocess.list2cmdline(cmd))
        def worker():
            try:
                x=subprocess.run(cmd,capture_output=True,text=True,errors='replace',timeout=200)
                self._note((x.stdout or '')[-8000:]);self._note((x.stderr or '')[-2500:]);self._note(f'Exit status: {x.returncode}')
            except Exception as e:self._note('ERROR: '+str(e))
            finally:self.busy=False
        threading.Thread(target=worker,daemon=True).start()

    def _cli_args(self):
        cli=self.cli.get().strip().strip('"')
        if not cli or not pathlib.Path(cli).is_file() and not __import__('shutil').which(cli):
            raise ValueError('Set a valid STM32_Programmer_CLI.exe path first.')
        return cli,self.mode.get(),self.port.get().strip(),int(self.baud.get())

    def _browse_cli(self):
        x=filedialog.askopenfilename(filetypes=[('Executable','*.exe')]);
        if x:self.cli.set(x)
    def _choose_backup(self):
        x=filedialog.asksaveasfilename(defaultextension='.bin',filetypes=[('Binary','*.bin')]);
        if x:self.backup.set(x)
    def _choose_firmware(self):
        x=filedialog.askopenfilename(filetypes=[('Firmware','*.bin *.mxa')]);
        if x:self.source.set(x)
    def _probe(self):
        try:
            cli,mode,port,baud=self._cli_args();self._run([cli,*connect_args(mode,port,baud)])
        except Exception as e:messagebox.showerror('Connection',str(e))
    def _option_bytes(self):
        try:
            cli,mode,port,baud=self._cli_args();self._run([cli,*connect_args(mode,port,baud),'-ob','displ'])
        except Exception as e:messagebox.showerror('Option bytes',str(e))
    def _do_backup(self):
        try:
            cli,mode,port,baud=self._cli_args();dest=self.backup.get().strip()
            if not dest:raise ValueError('Choose a backup output path first.')
            if pathlib.Path(dest).exists() and not messagebox.askyesno('Overwrite backup?',dest):return
            self._run(read_command(cli,mode,port,baud,dest,FLASH_START,0x20000))
        except Exception as e:messagebox.showerror('Backup',str(e))
    def _inspect(self):
        try:
            src=self.source.get().strip()
            if not src:raise ValueError('Choose a firmware file.')
            if src.lower().endswith('.mxa'):
                info=parse_mxa(src);msg=f'MXA header and CRC valid: {info}'
            else:
                info=inspect_firmware(src,int(self.addr.get(),0));msg=f'Binary: {info}'
            self._note(msg);messagebox.showinfo('Firmware preflight',msg)
        except Exception as e:messagebox.showerror('Image invalid',str(e))
    def _program(self):
        try:
            if not self.protect.get():raise ValueError('Read and check the safety acknowledgement first.')
            cli,mode,port,baud=self._cli_args();src=self.source.get().strip();target=int(self.addr.get(),0)
            cmd=flash_command(cli,mode,port,baud,src,target)
            if target < APP_START:
                challenge=tk.simpledialog.askstring('Legacy overwrite','Type OVERWRITE BOOTLOADER to permit writing below 0x08004000:')
                if challenge != 'OVERWRITE BOOTLOADER':return
            if not messagebox.askyesno('FINAL FLASH CONFIRMATION',f'WRITE + VERIFY {src}\nAddress: {hex(target)}\n\nThis may erase existing firmware. Continue?'):return
            self._run(cmd)
        except Exception as e:messagebox.showerror('Programming blocked',str(e))
    def _ports(self):
        if list_ports is None:return messagebox.showerror('pyserial missing','Run setup.bat first.')
        self._note('Available ports: '+', '.join(p.device+' '+p.description for p in list_ports.comports()))
    def _toggle_serial(self):
        if self.serial_dev:
            try:self.serial_dev.close()
            finally:self.serial_dev=None;self._note('UART closed');return
        if serial is None:return messagebox.showerror('pyserial missing','Run setup.bat first.')
        try:
            self.serial_dev=serial.Serial(self.port.get(),int(self.baud.get()),timeout=.1);self._note('UART connected')
            threading.Thread(target=self._serial_reader,daemon=True).start()
        except Exception as e:self.serial_dev=None;messagebox.showerror('UART',str(e))
    def _serial_reader(self):
        device=self.serial_dev
        while self.serial_dev is device and device and device.is_open:
            try:
                d=device.read(256)
                if d:self._note('UART < '+d.decode('utf-8',errors='replace').rstrip())
            except Exception as e:self._note('UART reader: '+str(e));break
    def _send_serial(self):
        if not self.serial_dev:return messagebox.showwarning('UART','Connect first.')
        try:
            self.serial_dev.write((self.serial_input.get()+'\r\n').encode());self._note('UART > '+self.serial_input.get())
        except Exception as e:messagebox.showerror('UART',str(e))
    def _network(self,path):
        host=self.host.get().strip()
        if not host or any(c in host for c in '/:@ ?#'):
            return messagebox.showerror('Network','Provide a LAN IPv4 or hostname without a URL path.')
        def worker():
            try:
                with urlopen('http://'+host+path,timeout=4) as r: self._note(f'HTTP {r.status} {path}: '+r.read(1024).decode('utf-8',errors='replace'))
            except Exception as e:self._note('Network: '+str(e))
        threading.Thread(target=worker,daemon=True).start()
    def _export(self):
        path=filedialog.asksaveasfilename(defaultextension='.txt',filetypes=[('Text','*.txt')]);
        if path:pathlib.Path(path).write_text(self.log.get('1.0','end'),encoding='utf-8');self._note('Log exported: '+path)
    def _close(self):
        if self.serial_dev:
            try:self.serial_dev.close()
            except Exception:pass
        self.destroy()

if __name__ == '__main__':
    import tkinter.simpledialog
    Studio().mainloop()