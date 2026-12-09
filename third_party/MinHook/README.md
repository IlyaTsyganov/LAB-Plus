# MinHook source provenance

Unmodified upstream sources are pinned to commit
`1e2fe868bfae031db0013b4a51b73bd294ec23d6` from the official
[TsudaKageyu/minhook repository](https://github.com/TsudaKageyu/minhook/tree/1e2fe868bfae031db0013b4a51b73bd294ec23d6).
The selected x64 source files are built as C, once for each native toolchain.
No upstream binary is included. `LICENSE.txt` includes the MinHook and HDE
redistribution notices; the complete notice is also packaged as
`Assets/licenses/MinHook-BSD2.txt`.

LAB Plus uses its decoder, relocated trampolines, queued activation and
thread-instruction-pointer repair. Observation hooks are restricted to audited
retail 1.1 entry points. Their owner disables observation and restores entries
on explicit stop; the pinned module and at most four successful trampolines
remain allocated until process exit so a late callback cannot execute freed code.
