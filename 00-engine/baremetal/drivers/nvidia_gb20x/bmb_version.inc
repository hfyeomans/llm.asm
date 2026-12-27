; BM-B version table: every value that depends on the GSP firmware release.
; BMB_FW=610 (primary, 610.43.02), BMB_FW=620 (Quorra, 620.70.10) or BMB_FW=570
; (fallback, 570.144), chosen at build time. Sources: 09-bmb-design sections
; 1.3, 1.5, 3.2, 3.4; sizes and offsets measured with tests/bmb_blobs.py and
; the Clang oracle on the matching OGKM tree.

%ifndef BMB_FW
%define BMB_FW 610
%endif

%if BMB_FW == 610
%define FW_NAME '610.43.02'
%define FW_VERSION_BYTES 10             ; .fwversion "610.43.02",0
%define GSP_ELF_BYTES 84277400
%define FWIMAGE_BYTES 84226048          ; .fwimage, file offset FWIMAGE_OFF
%define FMC_BYTES 287304
%define RMBOOT_BYTES 290816
%define RMDESC_BYTES 92                 ; RM_RISCV_UCODE_DESC v6
; OG610 kern_fsp_gh100.c:1404-1446: ALIGN(0x220000 + pmuReserved, 128 KiB).
%define FRTS_VIDMEM_OFFSET 0x1BC0000
; OG610 pmu/kern_pmu.c:66-127: ALIGN(0x950000 + 0x1040000 + 0x1000, 128 KiB).
%define PMU_RESERVED 0x19A0000
; OG610 g_kernel_gsp_nvoc.h:1881-1882 (kgspGetNonWprHeapSize_b5d989).
%define NONWPR_HEAP 0x300000
%define FMC_PARAMS_BYTES 88             ; GSP_FMC_BOOT_PARAMS, oracle 610
%define RMARGS_BYTES 152                ; GSP_ARGUMENTS_CACHED, oracle 610
; The CMDQ is pre-filled with SET_SYSTEM_INFO and SET_REGISTRY before the COT
; (NV r535/gsp.c:2216-2220). The 610 transport is msgq v1 (16-byte element).
%define QUEUE_PREFILL 1
; GSP FW heap size: OG610 gsp_fw_heap.h + kernel_gsp.c:6417-6470.  OS carveout
; + RM base + align_up(96 KiB * ceil(usable FB MiB / 1024), 1 MiB) + client
; alloc, clamped to 280 MiB.  32 GB: 135 MiB (0x8700000); 96 GB: 141 MiB
; (0x8D00000).  Computed at B0 from NV_VRAM_MIB (gsp_fw_heap_calc).
%define GSP_FW_HEAP_OS 0x1600000         ; 22 MiB, LIBOS3 baremetal
%define GSP_FW_HEAP_RM 0xE00000          ; 14 MiB, GH100/GB202 base
%define GSP_FW_HEAP_PER_GB 0x18000       ; 96 KiB per GB of usable FB
%define GSP_FW_HEAP_CLIENT 0x6000000     ; 96 MiB, 2048 client channels
%define GSP_FW_HEAP_UCODE_RECLAIM 0
%define GSP_FW_HEAP_MAX 0x11800000       ; 280 MiB, non-VGPU GH100/GB202 max
%elif BMB_FW == 620
%define FW_NAME '620.70.10'
%define FW_VERSION_BYTES 10             ; .fwversion "620.70.10",0
%define GSP_ELF_BYTES 18266264
%define FWIMAGE_BYTES 18214912          ; .fwimage (0x115F000), file offset FWIMAGE_OFF
; 620 GSP-RM reads its ucodes bindata through GSP_ARGUMENTS_CACHED.bindataArgs
; (OGKM 620 osinit.c requires ucodes_ga10x.bin). The file is an NVUCODES
; archive, 56,128,512 bytes (13,704 pages).
%define UCODES_BYTES 56128512
%define FMC_BYTES 287304
%define RMBOOT_BYTES 290816
%define RMDESC_BYTES 96                 ; RM_RISCV_UCODE_DESC v7
; OG620 kern_fsp_gh100.c:1458-1500: ALIGN_UP(VGA_WORKSPACE_SIZE 0x20000 +
; kfspGetExtraReservedMemorySize_GH100 0x1000 + kpmuReservedMemorySizeGet
; 0x900000, 128 KiB) = 0x940000.
%define FRTS_VIDMEM_OFFSET 0x940000
; OG620 g_kern_pmu_nvoc.h: kpmuReservedMemoryBackingStoreSizeGet_bdab1d (GB202)
; = 9 MiB, aligned to KPMU_RESERVED_MEMORY_ALIGNMENT (128 KiB).
%define PMU_RESERVED 0x900000
; OG620 kernel_gsp.c:488-496: ALIGN_UP(kgspGetNonWprHeapSizePortionForGsp_b5d989
; 0x300000 + gpuGetPmuReservedMemoryNonWprSize (0x1040000 + 0x1000), 64 KiB).
%define NONWPR_HEAP 0x1350000
%define FMC_PARAMS_BYTES 256            ; GSP_FMC_BOOT_PARAMS, oracle 620
%define RMARGS_BYTES 200                ; GSP_ARGUMENTS_CACHED, oracle 620
; 620 boots with GMCAPI GSP_INIT (NVKV system info) on the msgq v2 CMDQ, not
; the old SET_SYSTEM_INFO + SET_REGISTRY RPC prefill. QUEUE_PREFILL stays 1 so
; queue_rpc (the post-boot RM RPCs of S8/S9) is built; build_queues branches
; on BMB_FW == 620 before the prefill.
%define QUEUE_PREFILL 1
; OG620 gsp_fw_heap.h + kernel_gsp.c:8640-8660: 7 MiB OS carveout + 18 MiB RM
; base + align_up(96 KiB * ceil(FB/1 GiB), 1 MiB) + 96 MiB client alloc + 55 MiB
; ucode reclaim, clamped to 265 MiB.  32 GB: 179 MiB (0xB300000); 96 GB:
; 185 MiB (0xB900000).
%define GSP_FW_HEAP_OS 0x700000          ; 7 MiB, LIBOS3 baremetal
%define GSP_FW_HEAP_RM 0x1200000         ; 18 MiB, GH100+ base
%define GSP_FW_HEAP_PER_GB 0x18000       ; 96 KiB per GB of usable FB
%define GSP_FW_HEAP_CLIENT 0x6000000     ; 96 MiB, 2048 client channels
%define GSP_FW_HEAP_UCODE_RECLAIM 0x3700000 ; 55 MiB, GB202 fwHeapParamUcodeReclaim
%define GSP_FW_HEAP_MAX 0x10900000       ; 265 MiB, LIBOS3 baremetal max
%elif BMB_FW == 570
%define FW_NAME '570.144'
%define FW_VERSION_BYTES 8              ; .fwversion "570.144",0
%define GSP_ELF_BYTES 63571696
%define FWIMAGE_BYTES 63541248
%define FMC_BYTES 199240
%define RMBOOT_BYTES 200704
%define RMDESC_BYTES 84                 ; RM_RISCV_UCODE_DESC v5
; NV fsp/gh100.c:227 ALIGN(0x220000 + 0x1820000, 2 MiB); TG ip.py:347.
%define FRTS_VIDMEM_OFFSET 0x1C00000
%define PMU_RESERVED 0x1820000          ; NV r570/rm.c:42-50
%define NONWPR_HEAP 0x220000            ; NV r570/rm.c:42-50
%define FMC_PARAMS_BYTES 80             ; GSP_FMC_BOOT_PARAMS, oracle 570
%define RMARGS_BYTES 72                 ; GSP_ARGUMENTS_CACHED, oracle 570
; 570 uses an 80-byte queue element (oracle); its transport is not written,
; so the 570 build leaves the CMDQ empty and stops before GSP-RM RPCs.
%define QUEUE_PREFILL 0
%define GSP_FW_HEAP_OS 0x1600000
%define GSP_FW_HEAP_RM 0xE00000
%define GSP_FW_HEAP_PER_GB 0x18000
%define GSP_FW_HEAP_CLIENT 0x6000000
%define GSP_FW_HEAP_UCODE_RECLAIM 0
%define GSP_FW_HEAP_MAX 0x11800000
%if BMB_STEP >= 6
%error "BMB_FW=570 has no 570 RPC transport yet: build S2, S3 or S4 only"
%endif
%else
%error "BMB_FW must be 610, 620 or 570"
%endif

; Synthetic blob sizes for blob-free QEMU CI (strictly gated on BMB_SIM).
%ifdef BMB_SIM_BLOBS
%ifndef BMB_SIM
%error "BMB_SIM_BLOBS is a QEMU simulation test seam and requires BMB_SIM"
%endif
%define GSP_ELF_BYTES 16384
%define FWIMAGE_BYTES 8192
%define FMC_BYTES 4096
%define RMBOOT_BYTES 4096
%if BMB_FW == 620
%define UCODES_BYTES 2101248            ; 513 pages: two radix leaves (bmb_blobs.py synth)
%endif
%endif

; Queue / transport layout. 610 (and 570 S2-S4) uses msgq v1: 16-byte element
; header, 64-page CMDQ and 64-page STATQ, in-memory write pointers. 620 uses
; msgq v2: 24-byte element header, 64-page CMDQ (63 entries), 128-page STATQ
; (127 entries), head/tail in NV_PGSP_QUEUE_HEAD/TAIL and NV_PGSP_MSGQ_HEAD/TAIL.
%if BMB_FW == 620
%define QV2 1
%define RX_HDR 24                       ; RPC/GMCAPI payload offset in rx_wire
%define RX_BODY 56                      ; RPC body offset in rx_wire
%define RX_NVDM 12                      ; nvdmHeader offset in rx_wire
%define QUEUE_CMD_PAGES 64
%define QUEUE_STAT_PAGES 128
%define QUEUE_CMD_SIZE 0x40000
%define QUEUE_STAT_SIZE 0x80000
%define QUEUE_CMD_COUNT 63
%define QUEUE_STAT_COUNT 127
%define STATIC_BYTES 1608               ; GspStaticConfigInfo, oracle 620
%define STATIC_WPR_LAYOUT 1584
%define GMCAPI_HDR_BYTES 40
%define GMCAPI_RESPONSE_FLAG 0x01000000
%define GMCAPI_CMD_GSP_INIT 0x010001
%define GMCAPI_CMD_GSP_SUSPEND 0x010004
%define GMCAPI_GSP_INIT_MAX_RESP 0xC000 ; 48 KiB static-info response buffer
%else
%define QV2 0
%define RX_HDR 16
%define RX_BODY 48
%define RX_NVDM 4
%define QUEUE_CMD_PAGES 64
%define QUEUE_STAT_PAGES 64
%define QUEUE_CMD_SIZE 0x40000
%define QUEUE_STAT_SIZE 0x40000
%define QUEUE_CMD_COUNT 63
%define QUEUE_STAT_COUNT 63
%define STATIC_BYTES 1600
%define STATIC_WPR_LAYOUT 1576
%endif
%define QUEUE_ENTRY_OFF 0x1000          ; first entry offset in each queue
%define QUEUE_PAGES (1 + QUEUE_CMD_PAGES + QUEUE_STAT_PAGES) ; PT + CMDQ + STATQ

; Release-independent values (570, 610 and 620).
%define FWIMAGE_OFF 0x40                ; .fwimage file offset in all ELFs
%define SIG_BYTES 4096                  ; .fwsignature_gb20x
%define FRTS_BYTES 0x100000             ; NV gsp/gh100.c:163; TG ip.py:474
%define VGA_WORKSPACE 0x20000           ; OG610/OG620 kernel_gsp_gh100.c
%define COT_VERSION 2                   ; GB202: NV fsp/gb202.c:32; TG ip.py:347
%define WPR_MAGIC_VALUE 0xdc3aae21371a60b3 ; gsp_fw_wpr_meta.h (570/610/620)
%define WPR_REVISION 1                  ; gsp_fw_wpr_meta.h (570/610/620)
; RM_RISCV_UCODE_DESC fields read from RMDESC.BIN (oracle, 570/610/620).
%define DESC_APP_VERSION 28
%define DESC_MANIFEST_OFFSET 32
%define DESC_MONITOR_DATA_OFFSET 40
%define DESC_MONITOR_CODE_OFFSET 48

; Page counts of the GPU-visible buffers (section 1.2).
%define FRAMES ((FWIMAGE_BYTES + 4095) / 4096)
%define RADIX_LEAF ((FRAMES + 511) / 512)
%define RADIX_MID ((RADIX_LEAF + 511) / 512)
%define RADIX_PAGES (1 + RADIX_MID + RADIX_LEAF)
; GSP.ELF is read at host+ELF_SHIFT so that .fwimage starts on a page.
%define ELF_SHIFT (4096 - FWIMAGE_OFF)
%define ELF_PAGES ((ELF_SHIFT + GSP_ELF_BYTES + 4095) / 4096)
; 620 D12 bindata: one buffer holding the radix3 pages (root, mid, leaves)
; followed by the UCODES pages, the layout OGKM kgspCreateRadix3 builds.
%if BMB_FW == 620
%define UCODES_FRAMES ((UCODES_BYTES + 4095) / 4096)
%define BINDATA_LEAF ((UCODES_FRAMES + 511) / 512)
%define BINDATA_MID ((BINDATA_LEAF + 511) / 512)
%define BINDATA_RADIX_PAGES (1 + BINDATA_MID + BINDATA_LEAF)
%define BINDATA_PAGES (BINDATA_RADIX_PAGES + UCODES_FRAMES)
%define BINDATA_DATA_OFF (BINDATA_RADIX_PAGES * 4096)
%define BINDATA_LEAF_OFF ((1 + BINDATA_MID) * 4096)
%endif
