$ErrorActionPreference = 'Continue'
$ProgressPreference = 'SilentlyContinue'

$script:ROOT = "$env:LOCALAPPDATA/crosstalk" -replace '\\', '/'
if ($PSScriptRoot -and (Test-Path -LiteralPath (Join-Path $PSScriptRoot 'src') -PathType Container))
{
    $script:ROOT = ([IO.Path]::GetFullPath($PSScriptRoot) -replace '\\', '/').TrimEnd('/')
}
elseif ($PSScriptRoot -and (Test-Path -LiteralPath (Join-Path $PSScriptRoot '../../src') -PathType Container))
{
    $script:ROOT = ([IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..')) -replace '\\', '/').TrimEnd('/')
}
$script:BUILD_DIR = "$($script:ROOT)/build-win"
$script:LIST_PATH = "$($script:BUILD_DIR)/dangem/build-windows.lst"
$script:RELEASE_PATH = "$($script:BUILD_DIR)/dangem/RELEASE"
$script:LOG_PATH = "$($script:ROOT)/dangem.log"

$script:TITLE_MENU = ' DANGLING Ecosystem Manager r0.1'
$script:MENU_EXIT = '(F10 = Exit)'
$script:MENU_EXIT_W = 12
$script:SMALL_TEXT = 'terminal too small'
$script:NOT_BUILT_TEXT = 'Crosstalk is not compiled in this install'
$script:DEV_TEXT = '[Windows build support has been removed. To compile on Windows, use WSL2. Crosstalk compiled elsewhere (i.e. the Steam distribution) works without change.]'
$script:FRAME_WAIT = 16
$script:COL_MAX = 512
$script:ROW_MAX = 256

$script:ESC = [string][char]27
$script:BG = '48;2;10;10;20'
$script:TONE_NORMAL = 0
$script:TONE_BRIGHT = 1
$script:TONE_DIM = 2
$script:TONE_INVERSE = 3
$script:TONE_EDGE = 4
$script:TONE_SEQ = @(
    "${ESC}[0;38;2;207;210;255;${BG}m",
    "${ESC}[0;38;2;234;240;255;${BG}m",
    "${ESC}[0;38;2;143;176;255;${BG}m",
    "${ESC}[0;38;2;255;255;255;48;2;61;108;255m",
    "${ESC}[0;38;2;117;186;142;${BG}m"
)

$script:RELEASE = ''
$script:OUT_PATH = ''
$script:QUIT = 0
$script:LAUNCH = 0
$script:NOTICE = ''
$script:VIEW_LAUNCH = ''
$script:COL_CUNT = 0
$script:ROW_CUNT = 0
$script:FRAME_BUFF = New-Object System.Text.StringBuilder
$script:KEY = ''
$script:CTRL_C_SAVED = $false

function idiv([long]$lhs, [long]$rhs)
{
    return [long][Math]::Floor($lhs / $rhs)
}

function str_cut([string]$text, [long]$len)
{
    if ($len -le 0) { return '' }
    if ($text.Length -gt $len) { return $text.Substring(0, $len) }
    return $text
}

function str_pad([long]$len, [string]$ch)
{
    if ($len -le 0) { return '' }
    return $ch * $len
}

function time_epoch_get
{
    return [DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds()
}

function logging_line_wr([string]$level, [string]$text)
{
    New-Item -ItemType Directory -Force -Path $script:ROOT | Out-Null
    Add-Content -LiteralPath $script:LOG_PATH -Value "$(time_epoch_get) $level $text"
}

function core_init
{
    $script:OUT_PATH = ''
    $script:RELEASE = ''

    if (Test-Path -LiteralPath $script:LIST_PATH -PathType Leaf)
    {
        foreach ($line in [IO.File]::ReadAllLines($script:LIST_PATH))
        {
            if ($line.TrimEnd("`r") -cmatch '^out (.+)$')
            {
                $script:OUT_PATH = "$($script:ROOT)/$($Matches[1])"
                break
            }
        }
    }

    if (Test-Path -LiteralPath $script:RELEASE_PATH -PathType Leaf)
    {
        $line = ([IO.File]::ReadAllLines($script:RELEASE_PATH) | Select-Object -First 1)
        if ($null -eq $line) { $line = '' }
        $script:RELEASE = str_cut $line.TrimEnd("`r") 63
    }
}

function core_built_is
{
    return ($script:OUT_PATH -and (Test-Path -LiteralPath $script:OUT_PATH -PathType Leaf))
}

function core_view_fill
{
    if (-not $script:OUT_PATH)
    {
        $script:VIEW_LAUNCH = 'no build list in this install'
    }
    elseif (-not (core_built_is))
    {
        $script:VIEW_LAUNCH = "$($script:RELEASE); not compiled"
    }
    else
    {
        $script:VIEW_LAUNCH = "$($script:RELEASE); built"
    }
}

function ui_text_put([long]$col, [long]$row, [string]$text, [int]$tone)
{
    if ($row -ge $script:ROW_CUNT -or $col -ge $script:COL_CUNT) { return }

    $text = str_cut $text ($script:COL_CUNT - $col)

    if ($text.Length -eq 0) { return }

    [void]$script:FRAME_BUFF.Append("${ESC}[$($row + 1);$($col + 1)H").Append($script:TONE_SEQ[$tone]).Append($text)
}

function ui_row_fill([long]$col, [long]$row, [long]$len, [int]$tone)
{
    ui_text_put $col $row (str_pad $len ' ') $tone
}

function ui_frame_draw([long]$col, [long]$row, [long]$col_cunt, [long]$row_cunt)
{
    if ($col_cunt -lt 2 -or $row_cunt -lt 2) { return }

    $rhs = $col + $col_cunt - 1
    $base = $row + $row_cunt - 1
    $line = '+' + (str_pad ($col_cunt - 2) '=') + '+'

    ui_text_put $col $row $line $script:TONE_EDGE
    ui_text_put $col $base $line $script:TONE_EDGE

    for ($at = $row + 1; $at -lt $base; $at++)
    {
        ui_text_put $col $at '|' $script:TONE_EDGE
        ui_text_put $rhs $at '|' $script:TONE_EDGE
    }
}

function ui_vline_draw([long]$col, [long]$row, [long]$len)
{
    for ($at = 0; $at -lt $len; $at++) { ui_text_put $col ($row + $at) '|' $script:TONE_EDGE }
}

function ui_wrap_draw([long]$col, [long]$row, [long]$width, [long]$row_last, [string]$text, [int]$tone)
{
    $line = ''

    if ($width -le 0) { return }

    foreach ($word in ($text -split ' '))
    {
        if ($line.Length -gt 0 -and ($line.Length + 1 + $word.Length) -gt $width)
        {
            if ($row -gt $row_last) { return }
            ui_text_put $col $row $line $tone
            $row++
            $line = ''
        }

        if ($line.Length -gt 0) { $line = "$line $word" } else { $line = $word }
    }

    if ($line.Length -gt 0 -and $row -le $row_last) { ui_text_put $col $row (str_cut $line $width) $tone }
}

function ui_date_get
{
    return [DateTime]::UtcNow.ToString('dddd, MMM d, yyyy h:mm tt', [Globalization.CultureInfo]::InvariantCulture) + ' UTC'
}

function menu_item_draw([long]$col, [long]$row, [string]$key, [string]$label, [string]$view, [int]$tone)
{
    ui_text_put $col $row $key $script:TONE_INVERSE
    ui_text_put ($col + 2) $row $label $script:TONE_BRIGHT
    ui_text_put ($col + 4) ($row + 1) $view $tone
}

function ui_menu_draw
{
    if ($script:COL_CUNT -lt 40 -or $script:ROW_CUNT -lt 14)
    {
        ui_text_put 0 0 $script:SMALL_TEXT $script:TONE_BRIGHT
        return
    }

    $frame_col_cunt = $script:COL_CUNT - 2
    $frame_row_cunt = $script:ROW_CUNT - 2
    $inner_col = 2
    $inner_w = $frame_col_cunt - 2
    $mid = 1 + (idiv $frame_col_cunt 2)
    $base = $frame_row_cunt - 1

    ui_frame_draw 1 0 $frame_col_cunt $frame_row_cunt
    ui_row_fill $inner_col 1 $inner_w $script:TONE_INVERSE

    $line = (ui_date_get).PadLeft([Math]::Max(0, $inner_w - 1))
    if ($line.Length -le $inner_w - 1) { ui_text_put $inner_col 1 $line $script:TONE_INVERSE }

    ui_text_put $inner_col 1 $script:TITLE_MENU $script:TONE_INVERSE
    ui_text_put $inner_col 2 (str_pad $inner_w '=') $script:TONE_EDGE
    ui_vline_draw $mid 3 ($base - 3)

    ui_text_put ($inner_col + 3) 3 'run' $script:TONE_BRIGHT
    ui_text_put ($mid + 3) 3 'dev opts' $script:TONE_BRIGHT
    menu_item_draw ($inner_col + 3) 5 'L' '- Launch Crosstalk' $script:VIEW_LAUNCH $script:TONE_DIM
    ui_wrap_draw ($mid + 3) 5 ($frame_col_cunt - $mid - 4) ($base - 1) $script:DEV_TEXT $script:TONE_DIM

    ui_text_put $inner_col ($base + 1) $script:NOTICE $script:TONE_NORMAL
    ui_text_put (1 + $frame_col_cunt - $script:MENU_EXIT_W) ($base + 1) $script:MENU_EXIT $script:TONE_NORMAL
}

function core_frame_draw
{
    $row_cunt = [Console]::WindowHeight
    $col_cunt = [Console]::WindowWidth

    if ($row_cunt -gt 0 -and $col_cunt -gt 0)
    {
        $script:ROW_CUNT = [Math]::Min($row_cunt, $script:ROW_MAX)
        $script:COL_CUNT = [Math]::Min($col_cunt, $script:COL_MAX)
    }

    core_view_fill

    [void]$script:FRAME_BUFF.Clear()
    [void]$script:FRAME_BUFF.Append("${ESC}[?2026h${ESC}[H${ESC}[0;${BG}m${ESC}[2J")

    ui_menu_draw

    [void]$script:FRAME_BUFF.Append("${ESC}[0m${ESC}[?2026l")
    [Console]::Out.Write($script:FRAME_BUFF.ToString())
}

function core_launch_menu_req
{
    if (-not (core_built_is))
    {
        $script:NOTICE = $script:NOT_BUILT_TEXT
        return
    }

    $script:LAUNCH = 1
}

function core_key_route([string]$key)
{
    if ($key -ceq 'F10' -or $key -ceq 'q' -or $key -ceq 'ESC')
    {
        $script:QUIT = 1
        return
    }

    if ($key -ceq 'l') { core_launch_menu_req }
}

function core_key_rd
{
    $script:KEY = ''

    if (-not [Console]::KeyAvailable)
    {
        Start-Sleep -Milliseconds $script:FRAME_WAIT
        return
    }

    $info = [Console]::ReadKey($true)

    switch ($info.Key)
    {
        'Escape' { $script:KEY = 'ESC'; return }
        'F10' { $script:KEY = 'F10'; return }
    }

    $script:KEY = ([string]$info.KeyChar).ToLowerInvariant()
}

function run_term_enter
{
    $script:CTRL_C_SAVED = [Console]::TreatControlCAsInput
    [Console]::TreatControlCAsInput = $true
    [Console]::Out.Write("${ESC}]0;dangem${ESC}\${ESC}[?1049h${ESC}[?25l")
}

function run_term_leave
{
    [Console]::Out.Write("${ESC}[0m${ESC}[?25h${ESC}[?1049l")
    [Console]::TreatControlCAsInput = $script:CTRL_C_SAVED
}

function main([string[]]$argv)
{
    $now = 0

    if ($argv.Count -eq 1 -and $argv[0] -ceq '--launch-now')
    {
        $now = 1
    }
    elseif ($argv.Count -gt 0)
    {
        [Console]::Out.WriteLine("dangem: unknown argument; arg: $($argv[0])")
        return
    }

    if ([Console]::IsOutputRedirected -or [Console]::IsInputRedirected) { return }

    core_init

    if ($now -eq 1)
    {
        if (core_built_is) { $script:LAUNCH = 1 } else { $script:NOTICE = $script:NOT_BUILT_TEXT }
    }

    if ($script:LAUNCH -ne 1)
    {
        run_term_enter

        try
        {
            while ($script:QUIT -ne 1 -and $script:LAUNCH -ne 1)
            {
                core_frame_draw
                core_key_rd

                if ($script:KEY) { core_key_route $script:KEY }
            }
        }
        finally
        {
            run_term_leave
        }
    }

    if ($script:LAUNCH -ne 1) { return }

    logging_line_wr 'INFO' "dangem: launching; path: $($script:OUT_PATH)"
    Set-Location -LiteralPath $script:ROOT
    & $script:OUT_PATH
    if ($LASTEXITCODE -ne 0) { logging_line_wr 'ERR' "dangem: cmd failed; cmd: $($script:OUT_PATH); exit: $LASTEXITCODE" }
}

main $args
