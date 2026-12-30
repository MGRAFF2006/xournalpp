import { defineConfig, devices } from '@playwright/test';
const port = 8791;
export default defineConfig({
  testDir: 'tests', timeout: 180_000, expect: { timeout: 20_000 }, workers: 1, reporter: 'list', outputDir: 'test-results',
  use: { baseURL: process.env.APP_URL ?? `http://127.0.0.1:${port}/`, viewport: { width: 1180, height: 820 }, hasTouch: true, screenshot: 'only-on-failure' },
  projects: [{ name: 'chromium', use: { browserName: 'chromium' } }, { name: 'webkit', use: { ...devices['iPad Pro 11 landscape'] } }],
  ...(process.env.APP_URL ? {} : { webServer: { command: `node ../serve.mjs dist ${port}`, port, reuseExistingServer: true } }),
});
