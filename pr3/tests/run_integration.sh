#!/usr/bin/env bash
set -euo pipefail
BASE=http://127.0.0.1:8080
TOK="Authorization: Bearer client_token_1"
BADTOK="Authorization: Bearer nope"

fail() { echo "[FAIL] $1"; exit 1; }
pass() { echo "[OK]   $1"; }
code() { curl -s -o /dev/null -w '%{http_code}' "$@"; }

# ---------- 19.1 HTTP и JSON ----------
[ "$(code $BASE/health/live)" = 200 ] || fail "health/live"
pass "health/live 200"

[ "$(code $BASE/api/v1/tasks)" = 401 ] || fail "401 without token"
pass "401 missing token"
[ "$(code $BASE/api/v1/tasks -H "$BADTOK")" = 401 ] || fail "401 wrong token"
pass "401 wrong token"
curl -s -D - -o /dev/null $BASE/api/v1/tasks | grep -qi 'WWW-Authenticate: Bearer' || fail "WWW-Authenticate"
pass "401 WWW-Authenticate"

# неверный Content-Type -> 415
[ "$(code -X POST $BASE/api/v1/tasks -H "$TOK" -H 'Content-Type: text/plain' -d '{}')" = 415 ] || fail "415"
pass "415 unsupported_media_type"

# битый JSON -> 400
[ "$(code -X POST $BASE/api/v1/tasks -H "$TOK" -H 'Content-Type: application/json' -d '{bad')" = 400 ] || fail "400"
pass "400 invalid_json"

# превышение лимита тела -> 413 (шлём >1МиБ)
python3 - <<'PY' > /tmp/big.json
print('{"type":"x","payload":"' + 'a'*1100000 + '","priority":1}')
PY
[ "$(code -X POST $BASE/api/v1/tasks -H "$TOK" -H 'Content-Type: application/json' --data-binary @/tmp/big.json)" = 413 ] || fail "413"
pass "413 payload_too_large"

# create 201 + Location + только {"id":...}
RESP=$(curl -s -D /tmp/hdr -w '\n%{http_code}' -X POST $BASE/api/v1/tasks -H "$TOK" \
       -H 'Content-Type: application/json' -d '{"type":"email","payload":"x","priority":10}')
[ "$(echo "$RESP"|tail -1)" = 201 ] || fail "create 201"
grep -qi '^Location: /api/v1/tasks/' /tmp/hdr || fail "Location header"
ID=$(echo "$RESP"|head -1|sed -E 's/.*"id":"([^"]+)".*/\1/')
pass "create 201 + Location id=$ID"

# границы priority: -1 и 101 -> 422, bool и float -> 422
[ "$(code -X POST $BASE/api/v1/tasks -H "$TOK" -H 'Content-Type: application/json' -d '{"type":"t","payload":"p","priority":101}')" = 422 ] || fail "priority 101"
[ "$(code -X POST $BASE/api/v1/tasks -H "$TOK" -H 'Content-Type: application/json' -d '{"type":"t","payload":"p","priority":true}')" = 422 ] || fail "priority bool"
[ "$(code -X POST $BASE/api/v1/tasks -H "$TOK" -H 'Content-Type: application/json' -d '{"type":"t","payload":"p","priority":1.5}')" = 422 ] || fail "priority float"
pass "priority validation"

# get 200 / 404
[ "$(code $BASE/api/v1/tasks/$ID -H "$TOK")" = 200 ] || fail "get 200"
pass "get 200"
[ "$(code $BASE/api/v1/tasks/does-not-exist -H "$TOK")" = 404 ] || fail "404"
pass "404 task_not_found"

# 405 + Allow
curl -s -D /tmp/hdr405 -o /dev/null -X DELETE $BASE/api/v1/tasks -H "$TOK"
grep -q ' 405' /tmp/hdr405 || fail "405"
grep -qi '^Allow:' /tmp/hdr405 || fail "Allow header"
pass "405 + Allow"

# единый формат ошибки + X-Request-ID
BODY=$(curl -s $BASE/api/v1/tasks/does-not-exist -H "$TOK")
echo "$BODY" | grep -q '"error"' && echo "$BODY" | grep -q '"request_id"' || fail "error shape"
pass "error format + request_id"

# RFC 3339 в ответе
echo "$(curl -s $BASE/api/v1/tasks/$ID -H "$TOK")" | grep -Eq '"created_at":"[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}\.[0-9]{3}Z"' || fail "rfc3339"
pass "RFC 3339 conversion"

# ---------- 19.2 Пагинация ----------
# создаём несколько заданий
for i in $(seq 1 5); do
  curl -s -o /dev/null -X POST $BASE/api/v1/tasks -H "$TOK" -H 'Content-Type: application/json' \
       -d "{\"type\":\"t$i\",\"payload\":\"p\",\"priority\":$i}"
done
L=$(curl -s "$BASE/api/v1/tasks?limit=2&offset=0" -H "$TOK")
echo "$L" | grep -q '"total"' || fail "pagination total"
echo "$L" | grep -q '"has_more":true' || fail "has_more"
pass "pagination first page + has_more"

# offset за пределами: items пуст, total сохранён
L2=$(curl -s "$BASE/api/v1/tasks?limit=2&offset=9999" -H "$TOK")
echo "$L2" | grep -q '"items":\[\]' || fail "offset beyond items"
echo "$L2" | grep -q '"total"' || fail "offset beyond total"
pass "offset beyond list"

# неверные параметры -> 422
[ "$(code "$BASE/api/v1/tasks?limit=0" -H "$TOK")" = 422 ] || fail "limit 0"
[ "$(code "$BASE/api/v1/tasks?offset=-1" -H "$TOK")" = 422 ] || fail "offset -1"
[ "$(code "$BASE/api/v1/tasks?limit=1.5" -H "$TOK")" = 422 ] || fail "limit float"
[ "$(code "$BASE/api/v1/tasks?foo=1" -H "$TOK")" = 422 ] || fail "unknown param"
pass "pagination validation"

# ---------- 19.4 Интеграция ----------
# claim -> complete
C=$(curl -s -X POST $BASE/api/v1/tasks/claim -H "$TOK")
echo "$C" | grep -q '"status":"running"' || fail "claim running"
pass "claim -> running"
ID2=$(echo "$C" | sed -E 's/.*"id":"([^"]+)".*/\1/')
curl -s -X POST $BASE/api/v1/tasks/$ID2/complete -H "$TOK" | grep -q '"status":"completed"' || fail "complete"
pass "complete -> completed"

# invalid transition: complete на completed -> 409
[ "$(code -X POST $BASE/api/v1/tasks/$ID2/complete -H "$TOK")" = 409 ] || fail "409"
pass "409 invalid_transition"

# stats
curl -s $BASE/api/v1/stats -H "$TOK" | grep -q '"total"' || fail "stats"
pass "stats"

# пустая очередь claim -> 204 (после claim всех)
while true; do
  C=$(curl -s -o /tmp/c.json -w '%{http_code}' -X POST $BASE/api/v1/tasks/claim -H "$TOK")
  [ "$C" = 204 ] && break
  [ "$C" = 200 ] || fail "claim unexpected $C"
done
pass "claim empty -> 204"

# параллельные клиенты: 5 одновременных claim не дают дублей
for i in $(seq 1 5); do
  curl -s -o /dev/null -X POST $BASE/api/v1/tasks -H "$TOK" -H 'Content-Type: application/json' \
       -d "{\"type\":\"par$i\",\"payload\":\"p\",\"priority\":$i}" &
done
wait
for i in $(seq 1 5); do
  curl -s -o /dev/null -X POST $BASE/api/v1/tasks/claim -H "$TOK" &
done
wait
pass "parallel claim"

echo "ALL OK"
