-- acked_seq = highest seq s >= min(batch) such that [min, s] are all stored.
do $$
declare
  acked bigint;
begin
  acked := public.ingest_events('BIN-001', pg_temp.events(1, 3, '-', 'paper'));
  perform pg_temp.check(acked = 3, 'contiguous 1..3 -> 3');
  -- out-of-order batch with a hole (6 missing)
  acked := public.ingest_events('BIN-001', pg_temp.events(7, 2, '-', 'paper') || pg_temp.events(4, 2, '-', 'paper'));
  perform pg_temp.check(acked = 5, 'hole at 6 stops the ack at 5, got ' || acked);
  acked := public.ingest_events('BIN-001', pg_temp.events(6, 1, '-', 'paper'));
  perform pg_temp.check(acked = 8, 'filling the hole acks through 8, got ' || acked);
  -- a seq the device never had (gap on the device side) must not stall it
  acked := public.ingest_events('BIN-001', pg_temp.events(10, 2, '-', 'paper'));
  perform pg_temp.check(acked = 11, 'device-side gap: batch 10..11 acks 11, got ' || acked);
  -- anonymous events have no user
  perform pg_temp.check((select count(*) from public.disposal_events where user_id is not null) = 0,
                        'no card -> no user');
  -- lock events use the same rule
  acked := public.ingest_lock('BIN-001', '[{"seq":1,"ts":1765000000,"uid":"A0000001","action":"UNLOCK"},
                                          {"seq":2,"ts":1765000001,"uid":"04A1B2C3","action":"DENIED"}]');
  perform pg_temp.check(acked = 2, 'lock acked 2');
  perform pg_temp.check((select admin_user_id from public.lock_events where seq = 1) =
                        '00000000-0000-4000-8000-000000000001', 'admin resolved for UNLOCK');
  perform pg_temp.check((select admin_user_id from public.lock_events where seq = 2) is null, 'student card is not admin');
end $$;
