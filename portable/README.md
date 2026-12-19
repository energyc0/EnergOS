### Portable

This folder contains platform-dependent functions that each port must
implement. Port functions use the `p` prefix. Every port must provide a
**kernel_config.h** file defining its configuration and crt0 realization.

`kernel/critical.c` implements nestable `Enter_Critical()` and
`Exit_Critical()`. A single-core port only needs to implement
`pIRQ_Save()`/`pIRQ_Restore()`. An SMP port must additionally implement
`pGet_Core_Id()` and set `KERNEL_CORE_COUNT`; the common critical section
implementation then serializes outermost sections across cores. Local IRQ
masking alone is not sufficient for SMP.