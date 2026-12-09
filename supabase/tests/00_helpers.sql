-- Test helpers (loaded before every test file). Each test file runs inside a
-- transaction that is rolled back, so tests never see each other's data.
create or replace function pg_temp.check(p_ok boolean, p_msg text)
returns void language plpgsql as $$
begin
  if p_ok is distinct from true then raise exception 'FAILED: %', p_msg; end if;
end $$;

-- Acts as a signed-in user (same mechanism PostgREST uses: role + JWT claims).
create or replace function pg_temp.login(p_user uuid)
returns void language plpgsql as $$
begin
  perform set_config('request.jwt.claims', json_build_object('sub', p_user, 'role', 'authenticated')::text, true);
  perform set_config('role', 'authenticated', true);
end $$;

create or replace function pg_temp.logout()
returns void language plpgsql as $$
begin
  perform set_config('role', 'postgres', true);
  perform set_config('request.jwt.claims', '', true);
end $$;

-- n events for a card, seqs starting at p_from
create or replace function pg_temp.events(p_from int, p_n int, p_uid text, p_class text)
returns jsonb language sql as $$
  select jsonb_agg(jsonb_build_object('seq', s, 'ts', 1765000000 + s, 'uid', p_uid, 'fomo_class', p_class,
         'conf', 0.9, 'objects', 1, 'inductive', p_class = 'metal', 'final_class', p_class,
         'compartment', case p_class when 'plastic' then 1 when 'paper' then 2 when 'metal' then 3 else 4 end))
  from generate_series(p_from, p_from + p_n - 1) s;
$$;
