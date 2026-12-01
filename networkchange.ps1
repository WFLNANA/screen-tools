# Executed with elevation only after confirmation. Address changes affect IPv4 on one GUID.
$ErrorActionPreference = 'Stop'
$env:PSModulePath = Join-Path $PSHOME 'Modules'
try {
    if ($request.op -eq 'flush') { Clear-DnsClientCache; exit 0 }
    $guid = [Guid]$request.guid
    $adapter = Get-NetAdapter -IncludeHidden | Where-Object { [Guid]$_.InterfaceGuid -eq $guid } | Select-Object -First 1
    if (!$adapter) { exit 2 }
    if ($request.op -eq 'renew') {
        $nic = Get-CimInstance Win32_NetworkAdapterConfiguration -Filter ("InterfaceIndex=" + [int]$adapter.ifIndex) | Where-Object DHCPEnabled | Select-Object -First 1
        if (!$nic) { exit 2 }
        $r = Invoke-CimMethod -InputObject $nic -MethodName RenewDHCPLease
        if ($r.ReturnValue -ne 0) { exit 3 }
    } elseif ($request.op -eq 'dns') {
        $key = 'HKLM:\SYSTEM\CurrentControlSet\Services\Tcpip\Parameters\Interfaces\' + $guid.ToString('B')
        $current = @(((Get-ItemProperty -LiteralPath $key).NameServer -split '[,;\s]+') | Where-Object { $_ })
        if (($current -join ',') -ne ($request.expected -join ',')) { exit 4 }
        $config = Get-DnsClientServerAddress -InterfaceIndex $adapter.ifIndex -AddressFamily IPv4
        if ($request.servers.Count) {
            foreach ($entry in $request.servers) {
                if ([Net.IPAddress]::Parse($entry).AddressFamily -ne 'InterNetwork') { exit 5 }
            }
            $config | Set-DnsClientServerAddress -ServerAddresses ([string[]]$request.servers)
        } else { $config | Set-DnsClientServerAddress -ResetServerAddresses }
        $after = @(((Get-ItemProperty -LiteralPath $key).NameServer -split '[,;\s]+') | Where-Object { $_ })
        if (($after -join ',') -ne ($request.servers -join ',')) { exit 6 }
    } else { exit 5 }
} catch { exit 3 }
