-- Relinking: events made with an unassigned card earn points once the admin
-- assigns the card, exactly once.
do $$
declare
  carlo uuid := '00000000-0000-4000-8000-000000000105';
  awarded int;
begin
  perform public.ingest_events('BIN-001', pg_temp.events(1, 7, 'DEADBEEF', 'plastic'));
  perform pg_temp.check((select count(*) from public.disposal_events where uid = 'DEADBEEF' and user_id is null) = 7,
                        '7 anonymous events');
  -- Carlo already has 4 counted items of his own
  perform public.ingest_events('BIN-001', pg_temp.events(8, 4, '04A1B2C7', 'metal'));
  perform pg_temp.check((select balance from public.student_balances where user_id = carlo) = 0, '4 items -> 0');

  awarded := public.assign_card('DEADBEEF', carlo);  -- 11 items now
  perform pg_temp.check(awarded = 2, 'relink awards 2 points, got ' || awarded);
  perform pg_temp.check((select balance from public.student_balances where user_id = carlo) = 2, 'balance 2');
  perform pg_temp.check((select progress from public.student_balances where user_id = carlo) = 1, 'progress 1/5');
  perform pg_temp.check((select status from public.rfid_cards where uid = 'DEADBEEF') = 'active', 'card active');

  awarded := public.assign_card('DEADBEEF', carlo);  -- again: nothing new
  perform pg_temp.check(awarded = 0, 'second relink awards nothing');
  perform pg_temp.check((select balance from public.student_balances where user_id = carlo) = 2, 'still 2');

  -- events after the relink are linked directly
  perform public.ingest_events('BIN-001', pg_temp.events(12, 4, 'DEADBEEF', 'plastic'));
  perform pg_temp.check((select balance from public.student_balances where user_id = carlo) = 3, '15 items -> 3');
end $$;
