# Input is a JSON object supplied by the network page.
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
[Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
function Send-Result($item) {
    [Console]::WriteLine((ConvertTo-Json -Compress -InputObject $item))
}
try {
    if ($request.op -eq 'rank') {
        foreach ($server in $request.servers) {
            $times = @()
            foreach ($domain in 'www.qq.com.','www.microsoft.com.','www.baidu.com.') {
                $clock = [Diagnostics.Stopwatch]::StartNew()
                try {
                    $answers = Resolve-DnsName -Name $domain -Type A -Server $server -DnsOnly -NoHostsFile -QuickTimeout
                    if (@($answers | Where-Object { $_.Type -eq 'A' -and $_.IPAddress }).Count) {
                        $times += $clock.Elapsed.TotalMilliseconds
                    }
                } catch { }
            }
            $median = 0
            if ($times.Count) {
                $sorted = @($times | Sort-Object)
                $median = ($sorted[[int][Math]::Floor(($times.Count-1)/2)] + $sorted[[int][Math]::Floor($times.Count/2)]) / 2
            }
            Send-Result @{server=$server; passed=$times.Count; ms=[Math]::Round($median,1)}
        }
    } elseif ($request.op -eq 'diagnose') {
        $adapter = Get-NetAdapter -IncludeHidden | Where-Object { [Guid]$_.InterfaceGuid -eq [Guid]$request.guid } | Select-Object -First 1
        if (!$adapter) { throw '网卡已断开，请刷新网卡列表。' }
        $link = if ($adapter.Status -eq 'Up') { '已连接' } else { [string]$adapter.Status }
        Send-Result @{label='网卡链路'; value=$link}
        $ips = @(Get-NetIPAddress -InterfaceIndex $adapter.ifIndex -AddressFamily IPv4 -ErrorAction SilentlyContinue | Where-Object AddressState -eq 'Preferred')
        $ipText = ($ips.IPAddress -join '、')
        if (!$ipText) { $ipText = '缺少可用的 IPv4 地址' }
        elseif ($ipText -match '^169\.254\.') { $ipText += '（链路本地地址）' }
        Send-Result @{label='IPv4 地址'; value=$ipText}
        $route = Get-NetRoute -InterfaceIndex $adapter.ifIndex -AddressFamily IPv4 -DestinationPrefix '0.0.0.0/0' -ErrorAction SilentlyContinue | Sort-Object RouteMetric | Select-Object -First 1
        $gateway = if ($route) { $route.NextHop } else { '此网卡无默认路由' }
        Send-Result @{label='默认网关'; value=$gateway}
        try {
            $servers = (Get-DnsClientServerAddress -InterfaceIndex $adapter.ifIndex -AddressFamily IPv4).ServerAddresses
            if (!$servers) { throw '此网卡无 IPv4 DNS' }
            $a = Resolve-DnsName www.microsoft.com. -Type A -Server $servers[0] -DnsOnly -NoHostsFile -QuickTimeout
            if (!($a | Where-Object Type -eq 'A')) { throw '未返回 A 记录' }
            Send-Result @{label='DNS 解析'; value=("正常 · " + $servers[0])}
        } catch { Send-Result @{label='DNS 解析'; value=("失败 · " + $_.Exception.Message)} }
        try {
            $r = Invoke-WebRequest 'http://www.msftconnecttest.com/connecttest.txt' -UseBasicParsing -TimeoutSec 8 -MaximumRedirection 0
            if ($r.StatusCode -ne 200 -or ([string]$r.Content).Trim() -ne 'Microsoft Connect Test') { throw '响应与探测内容不符' }
            Send-Result @{label='Windows 联网探测'; value='正常'}
        } catch { Send-Result @{label='Windows 联网探测'; value='探测失败或需门户登录'} }
        try {
            $null = Invoke-WebRequest 'https://www.microsoft.com/' -Method Head -UseBasicParsing -TimeoutSec 8
            Send-Result @{label='系统 HTTPS 连接'; value='正常'}
        } catch { Send-Result @{label='系统 HTTPS 连接'; value='未能连接 Microsoft 站点，请检查代理或上游网络'} }
    } else { throw '未知检测操作' }
} catch {
    Send-Result @{error=$_.Exception.Message}
    exit 1
}
