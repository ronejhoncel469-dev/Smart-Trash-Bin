-- LOCAL DEVELOPMENT SEED ONLY. Never run on the production project.
-- Accounts (password for all: SmartBin-dev-2026):
--   admin@smartbin.local                      admin
--   2021-00101 .. 2021-00105 (student no.)    students, each with an active card
-- Device BIN-001, dev key "dev-key-BIN-001-local-only" with
-- DEVICE_KEY_PEPPER="dev-pepper-local-only" (see web/.env.example).
-- Rotate the key from the admin settings page before real use.

create extension if not exists pgcrypto with schema extensions;

do $$
declare
  v_pw text := extensions.crypt('SmartBin-dev-2026', extensions.gen_salt('bf'));
  r record;
begin
  for r in
    select * from (values
      ('00000000-0000-4000-8000-000000000001'::uuid, 'admin@smartbin.local'),
      ('00000000-0000-4000-8000-000000000101'::uuid, '2021-00101@students.smartbin.local'),
      ('00000000-0000-4000-8000-000000000102'::uuid, '2021-00102@students.smartbin.local'),
      ('00000000-0000-4000-8000-000000000103'::uuid, '2021-00103@students.smartbin.local'),
      ('00000000-0000-4000-8000-000000000104'::uuid, '2021-00104@students.smartbin.local'),
      ('00000000-0000-4000-8000-000000000105'::uuid, '2021-00105@students.smartbin.local')
    ) as t(id, email)
  loop
    insert into auth.users (instance_id, id, aud, role, email, encrypted_password, email_confirmed_at,
                            raw_app_meta_data, raw_user_meta_data, created_at, updated_at,
                            confirmation_token, email_change, email_change_token_new, recovery_token)
    values ('00000000-0000-0000-0000-000000000000', r.id, 'authenticated', 'authenticated', r.email, v_pw, now(),
            '{"provider":"email","providers":["email"]}', '{}', now(), now(), '', '', '', '')
    on conflict (id) do nothing;
    insert into auth.identities (provider_id, user_id, identity_data, provider, last_sign_in_at, created_at, updated_at)
    values (r.id::text, r.id, jsonb_build_object('sub', r.id::text, 'email', r.email, 'email_verified', true),
            'email', now(), now(), now())
    on conflict do nothing;
  end loop;
end $$;

insert into public.profiles (id, role, full_name, student_no, course_year, section) values
  ('00000000-0000-4000-8000-000000000001', 'admin', 'Bin Admin', null, null, null),
  ('00000000-0000-4000-8000-000000000101', 'student', 'Juan Dela Cruz', '2021-00101', 'BSCpE 4', 'A'),
  ('00000000-0000-4000-8000-000000000102', 'student', 'Maria Santos', '2021-00102', 'BSCpE 4', 'A'),
  ('00000000-0000-4000-8000-000000000103', 'student', 'Jose Rizal Reyes', '2021-00103', 'BSCpE 4', 'B'),
  ('00000000-0000-4000-8000-000000000104', 'student', 'Ana Villanueva', '2021-00104', 'BSIT 3', 'A'),
  ('00000000-0000-4000-8000-000000000105', 'student', 'Carlo Mendoza', '2021-00105', 'BSIT 3', 'B')
on conflict (id) do nothing;

insert into public.devices (id, name, location, api_key_hash) values
  ('BIN-001', 'Smart Bin 1', 'Engineering Building lobby',
   'dc77b3901581e02c8d8fcbc19ce6ee635f9a734e326e55afde288ed3fd35589c')
on conflict (id) do nothing;

insert into public.rfid_cards (uid, user_id, status) values
  ('A0000001', '00000000-0000-4000-8000-000000000001', 'active'),  -- admin card (opens the lock)
  ('04A1B2C3', '00000000-0000-4000-8000-000000000101', 'active'),
  ('04A1B2C4', '00000000-0000-4000-8000-000000000102', 'active'),
  ('04A1B2C5', '00000000-0000-4000-8000-000000000103', 'active'),
  ('04A1B2C6', '00000000-0000-4000-8000-000000000104', 'active'),
  ('04A1B2C7', '00000000-0000-4000-8000-000000000105', 'active'),
  ('DEADBEEF', null, 'unassigned')
on conflict (uid) do nothing;
