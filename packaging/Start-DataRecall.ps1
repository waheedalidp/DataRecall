[CmdletBinding(DefaultParameterSetName = 'Demo')]
param(
    [Parameter(Mandatory = $true, ParameterSetName = 'Demo')]
    [string]$DemoParent,
    [Parameter(ParameterSetName = 'Demo')]
    [ValidateRange(1024,65535)]
    [int]$Port = 8765,
    [Parameter(Mandatory = $true, ParameterSetName = 'Existing')]
    [string]$Config
)
$ErrorActionPreference = 'Stop'
try {
    $app = Join-Path $PSScriptRoot 'datarecall.exe'
    if (-not (Test-Path -LiteralPath $app -PathType Leaf)) {
        throw 'Extract the whole DataRecall archive before starting.'
    }
    if ($PSCmdlet.ParameterSetName -eq 'Demo') {
        $parent = Get-Item -LiteralPath $DemoParent
        if (-not $parent.PSIsContainer -or
            ($parent.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw 'Choose an existing private directory without a junction or symbolic link.'
        }
        $demo = Join-Path $parent.FullName ('datarecall-synthetic-' + [Guid]::NewGuid().ToString('N'))
        $principal = [Security.Principal.WindowsIdentity]::GetCurrent().User
        $acl = New-Object Security.AccessControl.DirectorySecurity
        $acl.SetAccessRuleProtection($true, $false)
        $acl.SetOwner($principal)
        $inherit = [Security.AccessControl.InheritanceFlags]::ContainerInherit -bor [Security.AccessControl.InheritanceFlags]::ObjectInherit
        $rule = [Security.AccessControl.FileSystemAccessRule]::new($principal,
            [Security.AccessControl.FileSystemRights]::FullControl, $inherit,
            [Security.AccessControl.PropagationFlags]::None, [Security.AccessControl.AccessControlType]::Allow)
        $acl.AddAccessRule($rule)
        $null = [IO.Directory]::CreateDirectory($demo, $acl)
        & $app dashboard prepare-demo $demo (Join-Path $PSScriptRoot 'demo-fixtures') $Port
        if ($LASTEXITCODE -ne 0) { throw 'Synthetic workspace initialization failed.' }
        Write-Host "Synthetic workspace: $demo"
        $Config = Join-Path $demo 'synthetic.dashboard.json'
    } elseif (-not (Test-Path -LiteralPath $Config -PathType Leaf)) {
        throw 'Choose an existing private dashboard configuration.'
    }
    & $app dashboard serve --config $Config
    exit $LASTEXITCODE
} catch {
    Write-Error ("DataRecall startup failed: " + $_.Exception.Message) -ErrorAction Continue
    exit 1
}
