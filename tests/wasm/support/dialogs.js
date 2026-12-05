// SPDX-License-Identifier: MPL-2.0
const { expect } = require('@playwright/test');

async function activeDialogButtonGeometry(page, consoleMessages) {
  const previous = consoleMessages.filter(
    message => message.includes('PJ_WASM_DIALOG_BUTTONS ok='),
  ).length;
  await page.evaluate(() => window.pjWasmReportDialogButtonsProbe());
  await expect.poll(
    () => consoleMessages.filter(message => message.includes('PJ_WASM_DIALOG_BUTTONS ok=')).length,
    { timeout: 10000 },
  ).toBeGreaterThan(previous);
  const message = consoleMessages.filter(
    entry => entry.includes('PJ_WASM_DIALOG_BUTTONS ok='),
  ).at(-1) || '';
  const match = message.match(/ok=(-?\d+),(-?\d+) cancel=(-?\d+),(-?\d+)/);
  expect(match, `unparseable active-dialog button geometry: ${message}`).not.toBeNull();
  return {
    ok: { x: Number(match[1]), y: Number(match[2]) },
    cancel: { x: Number(match[3]), y: Number(match[4]) },
  };
}


async function clickActiveDialogButton(page, screen, consoleMessages, button) {
  // The host chrome changes a dialog's size and centering, so ask Qt for the live canvas-global button
  // center and click it with a physical mouse event.
  await page.waitForTimeout(250);
  const geometry = await activeDialogButtonGeometry(page, consoleMessages);
  const point = geometry[button];
  expect(point.x, `${button} button is absent from the active dialog`).toBeGreaterThanOrEqual(0);
  expect(point.y, `${button} button is absent from the active dialog`).toBeGreaterThanOrEqual(0);
  await page.mouse.click(screen.x + point.x, screen.y + point.y);
}


// The open MessageBox: whether one is shown, its title, and each button's page-space center by label.
async function messageBox(page, screen, consoleMessages) {
  const before = consoleMessages.length;
  await page.evaluate(() => window.pjWasmReportMessageBoxProbe());
  await expect.poll(
    () => consoleMessages.slice(before).some(message => message.includes('PJ_WASM_MESSAGE_BOX_DONE')),
    { timeout: 10000 },
  ).toBe(true);
  const lines = consoleMessages.slice(before);
  const done = lines.find(message => message.includes('PJ_WASM_MESSAGE_BOX_DONE'))
    .match(/present=(\d) title=(.*) count=(\d+)/);
  const buttons = new Map(lines
    .map(message => message.match(/PJ_WASM_MESSAGE_BOX_BUTTON label=(.+) center=(-?\d+),(-?\d+)/))
    .filter(Boolean)
    .map(entry => [entry[1], { x: screen.x + Number(entry[2]), y: screen.y + Number(entry[3]) }]));
  return { present: done[1] === '1', title: done[2], buttons };
}


module.exports = { activeDialogButtonGeometry, clickActiveDialogButton, messageBox };
