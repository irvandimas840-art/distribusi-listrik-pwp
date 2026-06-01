from fastapi import APIRouter, Query, HTTPException
from database import get_pool
from datetime import datetime, timedelta

router = APIRouter(prefix="/kwh", tags=["KWH Power Plant"])


@router.get("/latest")
async def get_latest():
    """Ambil 1 data terbaru dari tabel kwh-pwp"""
    pool = await get_pool()
    async with pool.acquire() as conn:
        row = await conn.fetchrow(
            'SELECT * FROM "kwh-pwp" ORDER BY recorded_at DESC LIMIT 1'
        )
        if not row:
            raise HTTPException(status_code=404, detail="Data tidak ditemukan")
        return dict(row)


@router.get("/history")
async def get_history(
    limit: int = Query(default=100, le=1000),
    from_time: datetime = Query(default=None),
    to_time: datetime = Query(default=None),
):
    """Ambil history data, bisa filter by waktu"""
    pool = await get_pool()
    async with pool.acquire() as conn:
        if from_time and to_time:
            rows = await conn.fetch(
                'SELECT * FROM "kwh-pwp" WHERE recorded_at BETWEEN $1 AND $2 ORDER BY recorded_at DESC LIMIT $3',
                from_time, to_time, limit
            )
        elif from_time:
            rows = await conn.fetch(
                'SELECT * FROM "kwh-pwp" WHERE recorded_at >= $1 ORDER BY recorded_at DESC LIMIT $2',
                from_time, limit
            )
        else:
            rows = await conn.fetch(
                'SELECT * FROM "kwh-pwp" ORDER BY recorded_at DESC LIMIT $1',
                limit
            )
        return [dict(r) for r in rows]


@router.get("/summary")
async def get_summary():
    """Rata-rata, min, max dari 1 jam terakhir"""
    pool = await get_pool()
    async with pool.acquire() as conn:
        one_hour_ago = datetime.utcnow() - timedelta(hours=1)
        row = await conn.fetchrow(
            '''
            SELECT
                AVG(kw) as avg_kw, MAX(kw) as max_kw, MIN(kw) as min_kw,
                AVG(kvar) as avg_kvar,
                AVG(pf) as avg_pf,
                AVG(i1) as avg_i1, AVG(i2) as avg_i2, AVG(i3) as avg_i3,
                AVG(v1n) as avg_v1n, AVG(v2n) as avg_v2n, AVG(v3n) as avg_v3n,
                COUNT(*) as total_records
            FROM "kwh-pwp"
            WHERE recorded_at >= $1
            ''',
            one_hour_ago
        )
        return dict(row)
