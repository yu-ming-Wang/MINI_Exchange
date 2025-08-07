import { defineConfig } from 'vite';
import react from '@vitejs/plugin-react';

export default defineConfig({
  plugins: [react()],
  resolve: {
    extensions: ['.js', '.jsx'],  // ✅ 讓 Vite 正確解析 JSX
  },
  server: {
    proxy: {
      '/ws': {
        target: 'ws://localhost:8000', // FastAPI WebSocket 伺服器
        ws: true
      }
    }
  }
});
