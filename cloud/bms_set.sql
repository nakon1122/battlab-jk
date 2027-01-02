-- send_command also takes "bms_set" (several BMS settings at once, firmware 2.13.0). Checks that the board gets
-- only lists of numbers; the board itself checks every value against its limits.
do $m$
declare f text := pg_get_functiondef('public.send_command(uuid,text,jsonb)'::regprocedure);
begin
  if position('''bms_set''' in f) > 0 then return; end if;
  f := replace(f, '''bms_param'',', '''bms_param'',''bms_set'',');
  f := replace(f, 'length(p_args::text) > 400 then', 'length(p_args::text) > (case when p_cmd = ''bms_set'' then 900 else 400 end) then');
  f := replace(f, '  if p_cmd = ''ota'' and', '  if p_cmd = ''bms_set'' and (coalesce(p_args->>''s'', '''') || coalesce(p_args->>''w'', '''')) !~ ''^[0-9:,-]+$'' then
    raise exception ''bad args'';
  end if;
  if p_cmd = ''ota'' and');
  if position('''bms_set'' then 900' in f) = 0 or position('''bms_param'',''bms_set''' in f) = 0 or position('^[0-9:,-]+$' in f) = 0 then
    raise exception 'send_command looks different, not changed';
  end if;
  execute f;
end $m$;
