-- RLS: a student reads only their own rows; admins read everything; nobody
-- signed in as a user can call the device functions.
do $$
declare
  juan uuid := '00000000-0000-4000-8000-000000000101';
  maria uuid := '00000000-0000-4000-8000-000000000102';
  admin uuid := '00000000-0000-4000-8000-000000000001';
  n int;
begin
  perform public.ingest_events('BIN-001', pg_temp.events(1, 5, '04A1B2C3', 'plastic'));  -- juan
  perform public.ingest_events('BIN-001', pg_temp.events(6, 5, '04A1B2C4', 'metal'));    -- maria

  perform pg_temp.login(juan);
  select count(*) into n from public.disposal_events;
  perform pg_temp.check(n = 5, 'student A sees only own events, saw ' || n);
  select count(*) into n from public.disposal_events where user_id = maria;
  perform pg_temp.check(n = 0, 'student A cannot read student B events');
  select count(*) into n from public.profiles;
  perform pg_temp.check(n = 1, 'student sees only own profile, saw ' || n);
  select count(*) into n from public.points_ledger;
  perform pg_temp.check(n = 1, 'student sees only own ledger');
  select count(*) into n from public.student_balances;
  perform pg_temp.check(n = 1, 'student sees only own balance');
  select count(*) into n from public.rfid_cards;
  perform pg_temp.check(n = 1, 'student sees only own card');
  select count(*) into n from public.devices;
  perform pg_temp.check(n = 0, 'students cannot read devices (key hash)');
  select count(*) into n from public.alerts;
  perform pg_temp.check(n = 0, 'students cannot read alerts');
  select count(*) into n from public.leaderboard(null, null, 10);
  perform pg_temp.check(n = 5, 'leaderboard lists all 5 students, saw ' || n);

  begin
    perform public.ingest_events('BIN-001', pg_temp.events(20, 1, '04A1B2C3', 'plastic'));
    raise exception 'student could call ingest_events';
  exception when insufficient_privilege then null;
  end;
  begin
    perform public.record_points(juan, 5, 'ADJUST', 'cheat');
    raise exception 'student could adjust points';
  exception when insufficient_privilege then null;
  end;
  begin
    perform public.assign_card('DEADBEEF', juan);
    raise exception 'student could assign a card';
  exception when insufficient_privilege then null;
  end;
  begin
    update public.profiles set role = 'admin' where id = juan;
    get diagnostics n = row_count;
    perform pg_temp.check(n = 0, 'student cannot promote self');
  end;

  perform pg_temp.login(admin);
  select count(*) into n from public.disposal_events;
  perform pg_temp.check(n = 10, 'admin sees all events');
  select count(*) into n from public.devices;
  perform pg_temp.check(n = 1, 'admin sees devices');
  -- redemption: balance can't go negative
  perform public.record_points(juan, -1, 'REDEEMED', 'cash out P1');
  perform pg_temp.check((select balance from public.student_balances where user_id = juan) = 0, 'redeemed');
  begin
    perform public.record_points(juan, -1, 'REDEEMED', 'again');
    raise exception 'negative balance allowed';
  exception when raise_exception then
    if sqlerrm not like 'balance would be negative%' then raise; end if;
  end;
  perform pg_temp.logout();
end $$;
