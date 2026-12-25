# Keeps the phone's screen awake: every few minutes a swipe back and forth, through Touch Tool (tools/touch-tool,
# an app of its own on the phone; port 2323, a line a command, as telnet sends them).
#   powershell -ExecutionPolicy Bypass -File tools\touch-tool\keep-touch.ps1 [-Ip 192.168.0.162] [-Minutes 4]
# Coordinates of 1 or less are fractions of the screen: in the screen's own portrait pixels; the swipe goes down the middle and back (across, in a game held sideways).
param(
    [string]$Ip = "192.168.0.162",    # the HP x3 (mc-0011fa63ad3d) on Wi-Fi
    [int]$Port = 2323,
    [double]$Minutes = 4
)

function Send-Touch([string[]]$Lines) {
    $client = New-Object System.Net.Sockets.TcpClient
    try {
        $client.Connect($Ip, $Port)
        $stream = $client.GetStream()
        $writer = New-Object System.IO.StreamWriter($stream)
        $reader = New-Object System.IO.StreamReader($stream)
        foreach ($line in $Lines) {
            $writer.Write("$line`r`n")
            $writer.Flush()
            $answer = $reader.ReadLine()
            Write-Host ("{0:HH:mm:ss} {1} -> {2}" -f (Get-Date), $line, $answer)
        }
    } catch {
        Write-Host ("{0:HH:mm:ss} {1}:{2} not reachable: {3}" -f (Get-Date), $Ip, $Port, $_.Exception.Message)
    } finally {
        $client.Close()
    }
}

Write-Host "Swiping on ${Ip}:$Port every $Minutes minutes; Ctrl+C stops."
while ($true) {
    Send-Touch @("swipe 0.5 0.3 0.5 0.7 400", "swipe 0.5 0.7 0.5 0.3 400")
    Start-Sleep -Seconds ([int]($Minutes * 60))
}
