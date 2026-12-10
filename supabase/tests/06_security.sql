-- Visitors who are not signed in (the public "anon" key is in every browser)
-- must not reach the card or points functions, and the functions themselves
-- must refuse an anonymous caller even if a grant ever comes back.
do $$
declare
  juan uuid := '00000000-0000-4000-8000-000000000101';
  admin uuid := '00000000-0000-4000-8000-000000000001';
  n int;
begin
  -- 1. No execute grant for anon (or PUBLIC, which anon inherits)
  perform pg_temp.check(not has_function_privilege('anon', 'public.assign_card(text, uuid)', 'execute'),
                        'anon can execute assign_card');
  perform pg_temp.check(not has_function_privilege('anon', 'public.mark_card_lost(text)', 'execute'),
                        'anon can execute mark_card_lost');
  perform pg_temp.check(not has_function_privilege('anon',
                        'public.record_points(uuid, int, public.ledger_reason, text)', 'execute'),
                        'anon can execute record_points');
  perform pg_temp.check(not has_function_privilege('anon', 'public.leaderboard(text, text, int)', 'execute'),
                        'anon can execute leaderboard');
  -- signed-in users keep them (the functions check for admin themselves)
  perform pg_temp.check(has_function_privilege('authenticated', 'public.assign_card(text, uuid)', 'execute'),
                        'authenticated lost assign_card');
  perform pg_temp.check(has_function_privilege('authenticated', 'public.leaderboard(text, text, int)', 'execute'),
                        'authenticated lost leaderboard');

  -- 2. Acting as the anon role, exactly as PostgREST does
  perform set_config('request.jwt.claims', '{"role":"anon"}', true);
  perform set_config('role', 'anon', true);
  begin
    perform public.assign_card('DEADBEEF', juan);
    raise exception 'anon could assign a card';
  exception when insufficient_privilege then null;
  end;
  begin
    perform public.mark_card_lost('04A1B2C3');
    raise exception 'anon could mark a card lost';
  exception when insufficient_privilege then null;
  end;
  perform pg_temp.logout();

  -- 3. Defence in depth: the body refuses an anon JWT even when the caller has
  --    the privilege (here: the table owner, carrying anon claims)
  perform set_config('request.jwt.claims', '{"role":"anon"}', true);
  begin
    perform public.assign_card('DEADBEEF', juan);
    raise exception 'assign_card body accepted an anon caller';
  exception when insufficient_privilege then null;
  end;
  begin
    perform public.mark_card_lost('04A1B2C3');
    raise exception 'mark_card_lost body accepted an anon caller';
  exception when insufficient_privilege then null;
  end;
  perform set_config('request.jwt.claims', '', true);
  select count(*) into n from public.rfid_cards where uid = '04A1B2C3' and status = 'active';
  perform pg_temp.check(n = 1, 'card status changed by a refused call');

  -- 4. Admins (and trusted server code without a JWT) still can
  perform pg_temp.login(admin);
  perform public.assign_card('DEADBEEF', juan);
  perform public.mark_card_lost('DEADBEEF');
  perform pg_temp.logout();
  perform public.assign_card('CAFE0002', juan);
  select count(*) into n from public.rfid_cards where uid in ('DEADBEEF', 'CAFE0002') and user_id = juan;
  perform pg_temp.check(n = 2, 'admin / server could not assign cards, got ' || n);
end $$;

-- Triggers still fire for signed-in admins after their functions lost EXECUTE,
-- and admins still read and write cards through the split policies.
do $$
declare
  juan uuid := '00000000-0000-4000-8000-000000000101';
  admin uuid := '00000000-0000-4000-8000-000000000001';
  v_cfg int;
  v_cards int;
  n int;
begin
  select config_version, cards_version into v_cfg, v_cards from public.devices where id = 'BIN-001';
  perform pg_temp.login(admin);
  update public.devices set config = config || '{"min_conf":0.75}' where id = 'BIN-001';
  update public.profiles set section = 'Z' where id = juan;
  insert into public.rfid_cards (uid, user_id, status) values ('ABCD0001', juan, 'active');
  update public.rfid_cards set status = 'lost' where uid = 'ABCD0001';
  select count(*) into n from public.rfid_cards;
  perform pg_temp.check(n >= 2, 'admin cannot read cards');
  delete from public.rfid_cards where uid = 'ABCD0001';
  get diagnostics n = row_count;
  perform pg_temp.check(n = 1, 'admin cannot delete a card');
  perform pg_temp.logout();
  perform pg_temp.check((select config_version from public.devices where id = 'BIN-001') = v_cfg + 1,
                        'config trigger did not fire for an admin');
  perform pg_temp.check((select cards_version from public.devices where id = 'BIN-001') > v_cards,
                        'cards trigger did not fire for an admin');

  -- a student still cannot write cards
  perform pg_temp.login(juan);
  begin
    insert into public.rfid_cards (uid, user_id, status) values ('ABCD0002', juan, 'active');
    raise exception 'student could insert a card';
  exception when insufficient_privilege then null;
  end;
  perform pg_temp.logout();
end $$;
