"""What the queue asks Windows: processes, memory, graphics memory. Standard library only."""
import ctypes, os, shutil, subprocess, time
from ctypes import wintypes as w

k32 = ctypes.WinDLL('kernel32', use_last_error=True)
ntdll = ctypes.WinDLL('ntdll')
user32 = ctypes.WinDLL('user32')
GB = 1024 ** 3

# They serve every editor and compiler on the PC and stay when the job that started them ends.
HELPERS = {'zenserver.exe', 'zen.exe', 'unrealtraceserver.exe', 'mspdbsrv.exe', 'vbcscompiler.exe', 'vctip.exe',
           'conhost.exe', 'epicwebhelper.exe', 'crashreportclient.exe', 'crashreportclienteditor.exe'}


class MemoryStatus(ctypes.Structure):
    _fields_ = [('length', w.DWORD), ('load', w.DWORD)] + [(n, ctypes.c_ulonglong) for n in (
        'total', 'available', 'commit_total', 'commit_available', 'virtual_total', 'virtual_available', 'extended')]


class JobTimes(ctypes.Structure):
    _fields_ = [('user', ctypes.c_longlong), ('kernel', ctypes.c_longlong), ('period_user', ctypes.c_longlong),
                ('period_kernel', ctypes.c_longlong), ('faults', w.DWORD), ('total', w.DWORD), ('active', w.DWORD),
                ('terminated', w.DWORD)]


class ProcessList(ctypes.Structure):
    _fields_ = [('assigned', w.DWORD), ('count', w.DWORD), ('ids', ctypes.c_size_t * 4096)]


class LastInput(ctypes.Structure):
    _fields_ = [('size', w.UINT), ('tick', w.DWORD)]


k32.OpenProcess.restype = k32.CreateJobObjectW.restype = w.HANDLE
k32.OpenProcess.argtypes = [w.DWORD, w.BOOL, w.DWORD]
k32.CreateJobObjectW.argtypes = [ctypes.c_void_p, w.LPCWSTR]
k32.CloseHandle.argtypes = [w.HANDLE]
k32.AssignProcessToJobObject.argtypes = [w.HANDLE, w.HANDLE]
k32.TerminateProcess.argtypes = [w.HANDLE, w.UINT]
k32.QueryInformationJobObject.argtypes = [w.HANDLE, ctypes.c_int, ctypes.c_void_p, w.DWORD, ctypes.c_void_p]
k32.GetTickCount.restype = w.DWORD
ntdll.NtResumeProcess.argtypes = [w.HANDLE]


def memory():
    """(total, available) physical memory in GB."""
    m = MemoryStatus(length=ctypes.sizeof(MemoryStatus))
    k32.GlobalMemoryStatusEx(ctypes.byref(m))
    return m.total / GB, m.available / GB


def idle_seconds():
    """Since the last key or mouse movement of the person at the PC. None in the session of a service, as with SSH."""
    session = w.DWORD()
    k32.ProcessIdToSessionId(os.getpid(), ctypes.byref(session))
    if not session.value:
        return None
    last = LastInput(size=ctypes.sizeof(LastInput))
    user32.GetLastInputInfo(ctypes.byref(last))
    return ((k32.GetTickCount() - last.tick) & 0xFFFFFFFF) / 1000


class Name(ctypes.Structure):
    _fields_ = [('length', w.USHORT), ('most', w.USHORT), ('text', ctypes.c_void_p)]


class Entry(ctypes.Structure):
    _fields_ = [('next', w.ULONG), ('threads', w.ULONG), ('reserved', ctypes.c_longlong * 3), ('created', ctypes.c_longlong),
                ('user', ctypes.c_longlong), ('kernel', ctypes.c_longlong), ('name', Name), ('priority', w.LONG),
                ('pid', ctypes.c_void_p), ('parent', ctypes.c_void_p), ('handles', w.ULONG), ('session', w.ULONG),
                ('key', ctypes.c_void_p), ('sizes', ctypes.c_size_t * 2), ('faults', w.ULONG), ('more', ctypes.c_size_t * 8),
                ('private', ctypes.c_size_t)]


def everyone():
    """{process id: (file name in lower case, private memory in bytes, start time)} of all processes.
    Also of those that this process may not open: agents that work through SSH have other rights."""
    size = 1 << 20
    while True:
        buffer, needed = ctypes.create_string_buffer(size), w.ULONG()
        answer = ntdll.NtQuerySystemInformation(5, buffer, size, ctypes.byref(needed)) & 0xFFFFFFFF
        if answer != 0xC0000004:
            break
        size = needed.value + (1 << 18)
    if answer:
        raise OSError(f'Windows does not list its processes: {answer:x}')
    found, at = {}, 0
    while True:
        e = Entry.from_buffer(buffer, at)
        name = ctypes.wstring_at(e.name.text, e.name.length // 2).lower() if e.name.text else ''
        found[e.pid or 0] = (name, e.private, e.created)
        if not e.next:
            return found
        at += e.next


def born(pid):
    """Start time of a running process, 0 if there is none. With the id it names a process for good."""
    return everyone().get(pid, ('', 0, 0))[2]


def stop(pid, started):
    """Ends exactly this process: the id alone could belong to somebody else by now."""
    if not started or born(pid) != started:
        return
    handle = k32.OpenProcess(0x0001, False, pid)
    if handle:
        k32.TerminateProcess(handle, 1)
        k32.CloseHandle(handle)


class Value(ctypes.Structure):
    _fields_ = [('name', w.LPWSTR), ('status', w.DWORD), ('value', ctypes.c_longlong)]


def graphics_by_process():
    """{process id: bytes of dedicated graphics memory}. nvidia-smi does not know this on Windows."""
    try:
        pdh = ctypes.WinDLL('pdh')
        query, counter = w.HANDLE(), w.HANDLE()
        if pdh.PdhOpenQueryW(None, ctypes.c_size_t(0), ctypes.byref(query)):
            return {}
        try:
            pdh.PdhAddEnglishCounterW(query, r'\GPU Process Memory(*)\Dedicated Usage', ctypes.c_size_t(0), ctypes.byref(counter))
            pdh.PdhCollectQueryData(query)
            size, count = w.DWORD(0), w.DWORD(0)
            pdh.PdhGetFormattedCounterArrayW(counter, 0x400, ctypes.byref(size), ctypes.byref(count), None)
            if not size.value:
                return {}
            buffer = ctypes.create_string_buffer(size.value)
            if pdh.PdhGetFormattedCounterArrayW(counter, 0x400, ctypes.byref(size), ctypes.byref(count), buffer):
                return {}
            found = {}
            for item in ctypes.cast(buffer, ctypes.POINTER(Value))[:count.value]:
                parts = (item.name or '').split('_')
                if parts[0] == 'pid' and parts[1].isdigit():
                    found[int(parts[1])] = found.get(int(parts[1]), 0) + item.value
            return found
        finally:
            pdh.PdhCloseQuery(query)
    except (OSError, ValueError):
        return {}


def graphics():
    """(total, free) graphics memory in GB, or None without an NVIDIA card."""
    tool = shutil.which('nvidia-smi')
    if not tool:
        return None
    try:
        text = subprocess.run([tool, '--query-gpu=memory.total,memory.free', '--format=csv,noheader,nounits'],
                              capture_output=True, text=True, timeout=10, creationflags=0x08000000).stdout
        total, free = (float(x) / 1024 for x in text.splitlines()[0].split(','))
        return total, free
    except (OSError, ValueError, IndexError, subprocess.TimeoutExpired):
        return None


class Measured:
    """A command with everything it starts: runs at low priority, is measured and can be stopped as a whole."""

    def __init__(self, command, folder=None, env=None, out=None):
        self.job = k32.CreateJobObjectW(None, None)
        self.started = time.time()
        # suspended, so that nothing is started before the job object holds it; below normal priority
        self.process = subprocess.Popen(command, cwd=folder, env=env, stdout=out, stderr=subprocess.STDOUT,
                                        creationflags=0x4 | 0x4000)
        handle = int(self.process._handle)
        held = k32.AssignProcessToJobObject(self.job, handle)
        ntdll.NtResumeProcess(handle)
        if not held:
            self.process.kill()
            raise OSError('Windows does not let the queue hold this process')
        self.memory = self.graphics = self.peak_memory = self.peak_graphics = 0.0
        self.pids = {}

    def _alive(self):
        """{process id: (name, private memory, start time)} of what the command started, without the helpers."""
        listed = ProcessList()
        k32.QueryInformationJobObject(self.job, 3, ctypes.byref(listed), ctypes.sizeof(listed), None)
        everything = everyone()
        return {pid: everything[pid] for pid in listed.ids[:listed.count] if pid in everything and everything[pid][0] not in HELPERS}

    def sample(self):
        alive = self._alive()
        cards = graphics_by_process()
        self.pids = {pid: seen[2] for pid, seen in alive.items()}
        self.memory = sum(seen[1] for seen in alive.values()) / GB
        self.graphics = sum(cards.get(pid, 0) for pid in alive) / GB
        self.peak_memory = max(self.peak_memory, self.memory)
        self.peak_graphics = max(self.peak_graphics, self.graphics)

    def cores(self):
        """Average number of busy cores since the start, including processes that have ended."""
        times = JobTimes()
        k32.QueryInformationJobObject(self.job, 1, ctypes.byref(times), ctypes.sizeof(times), None)
        return (times.user + times.kernel) / 1e7 / max(time.time() - self.started, 0.1)

    def stop(self):
        for _ in range(5):
            alive = self._alive()
            if not alive:
                break
            for pid, seen in alive.items():
                stop(pid, seen[2])
            time.sleep(0.2)

    def close(self):
        """Ends what the command left behind."""
        self.stop()
        k32.CloseHandle(self.job)
