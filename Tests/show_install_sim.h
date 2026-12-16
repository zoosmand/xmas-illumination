/* Disposable XMUP bank model, never linked into firmware. */
#ifndef SHOW_INSTALL_SIM_H
#define SHOW_INSTALL_SIM_H
#include "show_transfer.h"
#include "show_library.h"

/** @brief Attach the host fixture for the lifetime of the test process.
 * @param pairs Eight simulated logical pairs.
 * @param playback Running library player owned by the harness.
 * @param view Stable ownership epoch supplied by the harness.
 */
void InstallSim_Init(uint8_t pairs[][2][SHOW_BANK_SIZE], ScenarioPlayer_TypeDef *playback,
                     const uint32_t *view);

/** @brief Accumulate a digest alongside the initial ordered library scan.
 * @param side Physical side within the logical fixture.
 * @param position Bank-relative byte offset.
 * @param bytes Borrowed 32-byte observation.
 */
void InstallSim_Observe(unsigned side, unsigned position, const uint8_t *bytes);

/** @brief Revoke all pending installation authority on loss of connection. */
void InstallSim_Disconnect(void);

/** @brief Advance one bounded step after playback service, including idle ticks.
 * @param now Current simulated millisecond tick.
 * @param frame Latched request until response, or NULL.
 * @param reply Required maximum-size wire buffer.
 * @retval Encoded bytes, zero while idle or pending.
 */
size_t InstallSim_Process(uint32_t now, const UploadProtocolParser_TypeDef *frame, uint8_t *reply);
#endif
