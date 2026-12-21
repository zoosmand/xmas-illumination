"""Check the linked RET6 image with the ARM toolchain and Python stdlib."""

from pathlib import Path
import struct
import subprocess
import sys


FORBIDDEN = {
    'pvPortMalloc', 'pvPortCalloc', 'vPortFree', 'malloc', 'calloc', 'realloc',
    'free', '_malloc_r', '_calloc_r', '_realloc_r', '_free_r', '_sbrk', '_sbrk_r',
}
VECTORS = {
    1: 'Reset_Handler', 11: 'SVC_Handler', 14: 'PendSV_Handler',
    15: 'SysTick_Handler', 16 + 12: 'DMA1_Channel2_IRQHandler',
    16 + 37: 'USART1_IRQHandler', 16 + 59: 'DMA2_Channel4_5_IRQHandler',
}


def read_symbols(nm: str, path: str) -> dict[str, int]:
    output = subprocess.check_output([nm, '--defined-only', path], text=True)
    return {fields[2]: int(fields[0], 16) for line in output.splitlines()
            if len(fields := line.split()) == 3}


def check(symbols: dict[str, int], image: bytes, port: dict[str, int],
          profile: str = 'readonly', probe: str = '0', dhcp: str = '0',
          http: str = '0') -> None:
    if any(flag not in ('0', '1') for flag in (probe, dhcp, http)):
        raise ValueError('invalid network build flags')
    if (probe == '1' and profile != 'library') or (dhcp == '1' and probe != '1'):
        raise ValueError('Ethernet requires the read-only library probe')
    if http == '1' and dhcp != '1':
        raise ValueError('HTTP requires DHCP')
    for enabled, names in (
        (http, {'W5500Http_Reset', 'W5500Http_Process', 'HttpApi_Process',
                'W5500Ntp_Process', 'NtpClient_Process'}),
        (probe, {'W5500Probe_Init', 'W5500Probe_Process'}),
        (dhcp, {'W5500Dhcp_Start', 'W5500Dhcp_Process', 'DhcpClient_Prepare', 'DhcpClient_Receive'}),
    ):
        if names.intersection(symbols) != (names if enabled == '1' else set()):
            raise ValueError('network build flags do not match linked firmware')
    handlers = {VECTORS[index] for index in (11, 14, 15)}
    if not handlers.issubset(port):
        raise ValueError('ARM_CM3 port must define SVC, PendSV and SysTick')
    required = {'vTaskStartScheduler', 'xTaskCreateStatic', 'xPortStartScheduler',
                'vApplicationGetIdleTaskMemory', 'vApplicationStackOverflowHook',
                'uxTaskGetStackHighWaterMark', 'vApplicationTickHook'}
    missing = required.difference(symbols)
    if missing:
        raise ValueError('missing scheduler symbols: ' + ', '.join(sorted(missing)))
    loader = {'NorLoader_Init', 'NorLoader_Process', 'NorLoader_GetImage',
              'NorSpi1_Transfer', 'ScenarioSlot_Open', 'ScenarioSlot_Select'}
    if loader.difference(symbols):
        raise ValueError('missing read-only loader symbols: '
                         + ', '.join(sorted(loader.difference(symbols))))
    storage = {'Eeprom_Write', 'Eeprom_Read', 'UploadService_Init',
               'ScenarioUpdater_Init', 'ScenarioUpdater_Continue', 'ScenarioUpdater_Process'}.intersection(symbols)
    storage.update(s for s in symbols if s.startswith(
        ('W25Q64_Write', 'W25Q64_Erase', 'W25Q64_Program', 'W25Q64_SetProtection')))
    if profile != 'recovery':
        storage.update(s for s in symbols if s.startswith(
            ('NorRepair_', 'norRepair_', 'NorUpload_Repair', 'norUpload_BeginRepair')))
    if profile in ('library', 'show-provision'):
        required = {'ShowLibrary_List', 'ShowLibrary_Select', 'ShowLibrary_Next',
                    'ShowLibrary_Process', 'ShowBank_Start', 'ShowMap_GetReadAddress'}
        if required.difference(symbols):
            raise ValueError('incomplete library profile')
    else:
        storage.update(s for s in symbols if s.startswith(('ShowLibrary_', 'ShowBank_')))
    if profile == 'show-provision':
        required = {'ShowTransfer_Process', 'ShowProvision_Process', 'NorSpi1_ShowTransfer',
                    'XmupEpoch_Seed', 'ShowBank_CheckStage'}
        if required.difference(symbols):
            raise ValueError('incomplete show provisioning profile')
    else:
        storage.update(s for s in symbols if s.startswith(
            ('ShowTransfer_', 'ShowInstall_', 'ShowProvision_', 'NorSpi1_Show'))
            or (s.startswith(('ShowLibrary_', 'ShowBank_')) and 'Stage' in s))
    if profile in ('readonly', 'library', 'show-provision'):
        if profile != 'show-provision':
            storage.update(s for s in symbols if s.startswith('XmupEpoch_'))
        storage.update(s for s in symbols if s.startswith(
            ('NorWriter_', 'norWriter_', 'NorInstall_', 'norInstall_', 'NorAudit_',
             'norAudit_', 'NorUpload_', 'norUpload_', 'NorSpi1_Update')))
    elif profile in ('update', 'provision', 'recovery'):
        mandatory = {'NorSpi1_UpdateTransfer', 'NorWriter_StartProgram', 'NorWriter_StartErase',
                     'NorWriter_StartRecovery', 'NorUpload_Process', 'NorUpload_Handle',
                     'NorAudit_Process', 'NorInstall_Process', 'XmupEpoch_Seed'}
        if profile == 'recovery':
            mandatory.update({'NorRepair_Start', 'NorRepair_Scan', 'NorRepair_CopyPage',
                              'NorRepair_Recheck', 'NorRepair_Process', 'NorRepair_EraseTarget',
                              'NorUpload_RepairSession', 'ScenarioImage_ExtendCrc32'})
        if mandatory.difference(symbols):
            raise ValueError('incomplete NOR profile: ' + ', '.join(sorted(mandatory.difference(symbols))))
        if ('NorSpi1_FirstInstall' in symbols) != (profile == 'provision'):
            raise ValueError('first-install permission mismatch')
    else:
        raise ValueError('unknown NOR profile')
    if storage:
        raise ValueError('forbidden storage path: ' + ', '.join(sorted(storage)))
    heap = FORBIDDEN.intersection(symbols)
    if heap:
        raise ValueError('linked heap functions: ' + ', '.join(sorted(heap)))
    if not 0x1E4 <= len(image) <= 512 * 1024:
        raise ValueError('invalid Flash image length')
    vectors = struct.unpack_from('<121I', image)
    if vectors[0] != 0x20010000 or vectors[120] != 0xF1E0F85F:
        raise ValueError('incorrect initial MSP or high-density boot vector')
    for index, name in VECTORS.items():
        address = vectors[index]
        if address != (symbols[name] | 1) or not 0x080001E4 <= address < 0x08000000 + len(image):
            raise ValueError(f'incorrect vector for {name}')
        if name != 'DMA2_Channel4_5_IRQHandler' and symbols[name] == symbols['Default_Handler']:
            raise ValueError(f'unhandled exception: {name}')
    if not (0x20000000 <= symbols['_sdata'] <= symbols['_edata'] <= symbols['_sbss']
            <= symbols['_ebss'] <= 0x20010000 - symbols['_Min_Stack_Size']):
        raise ValueError('invalid SRAM layout or insufficient MSP reservation')


if __name__ == '__main__':
    nm, elf, binary, port_object, *options = sys.argv[1:]
    try:
        check(read_symbols(nm, elf), Path(binary).read_bytes(), read_symbols(nm, port_object), *options)
    except (KeyError, ValueError) as error:
        sys.exit(f'RET6 image check failed: {error}')
