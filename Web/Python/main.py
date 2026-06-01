import asyncio
import json
import os
import threading
from contextlib import asynccontextmanager

import paho.mqtt.client as mqtt
from dotenv import load_dotenv
from fastapi import FastAPI, WebSocket, WebSocketDisconnect
from fastapi.middleware.cors import CORSMiddleware

from database import get_pool, close_pool
from routers import kwh

load_dotenv()

# ─── WebSocket connection manager ───────────────────────────────────────────
class ConnectionManager:
    def __init__(self):
        self.active: list[WebSocket] = []

    async def connect(self, ws: WebSocket):
        await ws.accept()
        self.active.append(ws)

    def disconnect(self, ws: WebSocket):
        self.active.remove(ws)

    async def broadcast(self, data: dict):
        for ws in list(self.active):
            try:
                await ws.send_json(data)
            except Exception:
                self.active.remove(ws)

manager = ConnectionManager()
loop: asyncio.AbstractEventLoop = None


# ─── MQTT Subscriber ─────────────────────────────────────────────────────────
def on_message(client, userdata, message):
    """Terima pesan dari MQTT, broadcast ke semua WebSocket client"""
    try:
        payload = json.loads(message.payload.decode())
        if loop and loop.is_running():
            asyncio.run_coroutine_threadsafe(manager.broadcast(payload), loop)
    except Exception as e:
        print(f"[MQTT] Error parsing message: {e}")


def start_mqtt():
    client = mqtt.Client()
    client.on_message = on_message
    client.connect(os.getenv("MQTT_HOST"), int(os.getenv("MQTT_PORT")))
    client.subscribe(os.getenv("MQTT_TOPIC"))
    client.loop_forever()


# ─── Lifespan (startup & shutdown) ───────────────────────────────────────────
@asynccontextmanager
async def lifespan(app: FastAPI):
    global loop
    loop = asyncio.get_event_loop()

    # Init DB pool
    await get_pool()
    print("[DB] Connection pool ready")

    # Start MQTT subscriber di background thread
    mqtt_thread = threading.Thread(target=start_mqtt, daemon=True)
    mqtt_thread.start()
    print("[MQTT] Subscriber started")

    yield

    await close_pool()
    print("[DB] Connection pool closed")


# ─── App ──────────────────────────────────────────────────────────────────────
app = FastAPI(
    title="Power Plant Monitoring API",
    version="1.0.0",
    lifespan=lifespan,
)

app.add_middleware(
    CORSMiddleware,
    allow_origins=["*"],  # ganti dengan domain frontend kamu di production
    allow_methods=["*"],
    allow_headers=["*"],
)

# REST endpoints
app.include_router(kwh.router)


# ─── WebSocket endpoint ───────────────────────────────────────────────────────
@app.websocket("/ws/realtime")
async def websocket_realtime(websocket: WebSocket):
    """
    Frontend connect ke sini untuk terima data realtime dari MQTT.
    Contoh di JS: const ws = new WebSocket("ws://localhost:8000/ws/realtime")
    """
    await manager.connect(websocket)
    print(f"[WS] Client connected. Total: {len(manager.active)}")
    try:
        while True:
            await websocket.receive_text()  # keep connection alive
    except WebSocketDisconnect:
        manager.disconnect(websocket)
        print(f"[WS] Client disconnected. Total: {len(manager.active)}")


# ─── Health check ─────────────────────────────────────────────────────────────
@app.get("/")
async def root():
    return {"status": "ok", "service": "Power Plant Monitoring API"}
