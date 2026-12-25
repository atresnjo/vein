// Starting a program in a job, which ends all it started: with the last handle to it, so also when the app is killed.
// Everything here may be called on any thread.
#pragma once
#include "../system/system.h"

namespace vein::programs {

/// What to run: a whole path or a name in `PATH`, "" for the user's shell; its folder, "" for the app's own.
struct Command {
    std::string name;
    std::vector<std::string> args;
    std::wstring folder;
    sys::Pairs names;      // of its environment, beyond the app's
    bool terminal = false; // it runs in one
};
/// The three things a program has from the start. Null ones are the console's.
struct Ends { HANDLE in = nullptr, out = nullptr, err = nullptr; };
struct Started { sys::Handle process; DWORD id = 0; };

/// A new job that ends with its last handle, which only this process has.
sys::Handle newJob(DWORD &error);
/// Starts it in `job`, and in `console` when there is one. It runs only once it is certain to be in the job.
std::optional<Started> launch(const Command &c, HANDLE job, HPCON console, const Ends &ends, sys::Failure &why);
/// The processes in a job now.
std::vector<DWORD> inside(HANDLE job);
/// Holds all threads of a job still, or lets them go on.
void hold(HANDLE job, bool still);
/// Asks the windows of a job to close.
void closeWindows(HANDLE job);

/// Two ends of a pipe: ours, for overlapped reading or writing, and the program's.
struct Pipe { sys::Handle ours, theirs; };
/// `reads` when we read. `given`: a program can get its end handed on. The error, or 0.
DWORD open(Pipe &p, bool reads, bool given);

}
