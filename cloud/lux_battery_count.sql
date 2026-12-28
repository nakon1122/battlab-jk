-- Battery count and total Ah as the LuxPower inverter reads them from the BMS (batParallelNum / batCapacity).
-- lux-poll stores them in latest.data as bpar / bcap; while a board reads the dongles it asks the cloud every 5 minutes.
alter table public.lux_accounts add column if not exists bank_at timestamptz, add column if not exists bank jsonb;

create or replace function public.lux_bank_due(p_owner uuid) returns boolean
language plpgsql security definer set search_path to 'public' as $$
begin
  update public.lux_accounts set bank_at = now()
   where owner = p_owner and (bank_at is null or bank_at < now() - interval '4 minutes 30 seconds');
  return found;
end $$;

create or replace function public.lux_set_bank(p_owner uuid, p_sn text, p_bpar int, p_bcap real, p_raw jsonb default null) returns void
language plpgsql security definer set search_path to 'public' as $$
begin
  if p_raw is not null then update public.lux_accounts set bank = coalesce(bank, '{}'::jsonb) || jsonb_build_object(p_sn, p_raw) where owner = p_owner; end if;
  if p_bpar is null or p_bpar < 0 or p_bpar > 64 then return; end if;
  update public.latest l set data = l.data || jsonb_strip_nulls(jsonb_build_object('bpar', p_bpar, 'bcap', p_bcap))
    from public.devices d where d.id = l.device_id and d.owner = p_owner and d.ext_id = p_sn and d.kind = 'inverter';
end $$;

revoke all on function public.lux_bank_due(uuid) from public, anon, authenticated;
revoke all on function public.lux_set_bank(uuid, text, int, real, jsonb) from public, anon, authenticated;
grant execute on function public.lux_bank_due(uuid) to service_role;
grant execute on function public.lux_set_bank(uuid, text, int, real, jsonb) to service_role;
