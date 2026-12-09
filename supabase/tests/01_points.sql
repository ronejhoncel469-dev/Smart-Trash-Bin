-- Points: 5 plastic/metal items = 1 point, paper/unknown = 0, rejected = 0,
-- duplicate seq ignored.
do $$
declare
  juan uuid := '00000000-0000-4000-8000-000000000101';
  maria uuid := '00000000-0000-4000-8000-000000000102';
  acked bigint;
  bal int;
begin
  -- 5 plastic -> 1 point
  acked := public.ingest_events('BIN-001', pg_temp.events(1, 5, '04A1B2C3', 'plastic'));
  perform pg_temp.check(acked = 5, 'acked_seq after 1..5 is 5, got ' || acked);
  select balance into bal from public.student_balances where user_id = juan;
  perform pg_temp.check(bal = 1, '5 items -> 1 point, got ' || bal);

  -- 10 counted (plastic + metal) -> 2 points
  acked := public.ingest_events('BIN-001', pg_temp.events(6, 5, '04A1B2C3', 'metal'));
  select balance into bal from public.student_balances where user_id = juan;
  perform pg_temp.check(bal = 2, '10 items -> 2 points, got ' || bal);
  perform pg_temp.check((select progress from public.student_balances where user_id = juan) = 0, 'progress 0/5');

  -- paper and unknown never count
  perform public.ingest_events('BIN-001', pg_temp.events(11, 6, '04A1B2C4', 'paper'));
  perform public.ingest_events('BIN-001', pg_temp.events(17, 6, '04A1B2C4', 'unknown'));
  select balance into bal from public.student_balances where user_id = maria;
  perform pg_temp.check(bal = 0, 'paper/unknown -> 0 points, got ' || bal);

  -- rejected / bin full (compartment 0) never counts
  perform public.ingest_events('BIN-001', jsonb_build_array(jsonb_build_object(
    'seq', 23, 'ts', 0, 'uid', '04A1B2C4', 'fomo_class', 'plastic', 'conf', 0.9, 'objects', 2,
    'inductive', false, 'final_class', 'plastic', 'compartment', 0)));
  perform pg_temp.check((select counted_items from public.student_balances where user_id = maria) = 0,
                        'compartment 0 is not counted');

  -- duplicate upload of the same batch: same rows, same points
  acked := public.ingest_events('BIN-001', pg_temp.events(1, 10, '04A1B2C3', 'plastic'));
  perform pg_temp.check(acked = 23, 'duplicate batch still acks the contiguous run, got ' || acked);
  perform pg_temp.check((select count(*) from public.disposal_events where device_id = 'BIN-001') = 23,
                        'duplicates ignored (23 rows)');
  select balance into bal from public.student_balances where user_id = juan;
  perform pg_temp.check(bal = 2, 'duplicates never double-count, got ' || bal);
  perform pg_temp.check((select count(*) from public.points_ledger where user_id = juan and reason = 'EARNED') = 2,
                        'exactly 2 EARNED rows');

  -- running the award again is a no-op (idempotent)
  perform pg_temp.check(public.award_points(juan) = 0, 'award_points is idempotent');
end $$;
