import { defineConfig } from 'vite';

export default defineConfig({
  base: './',
  build: {
    outDir: '../wwwroot/ui',
    emptyOutDir: true,
  },
});
