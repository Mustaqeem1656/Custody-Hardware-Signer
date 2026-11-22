import { defineConfig } from 'vite';
import react from '@vitejs/plugin-react';

// Dev server on :5173. Any request to /api/* is forwarded to the C++
// backend on :8080, so the browser only ever talks to one origin.
export default defineConfig({
  plugins: [react()],
  server: {
    port: 5173,
    strictPort: true,
    proxy: {
      '/api': { target: 'http://localhost:8080', changeOrigin: true },
    },
  },
});
