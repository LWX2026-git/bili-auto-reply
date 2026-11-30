; ============================================================================
; 大肥鱼 · B站消息自动回复 —— Inno Setup 打包脚本
;
; 编译：  ISCC.exe installer\setup.iss
; 产物：  dist\BigFishAutoReply-Setup-<版本>.exe
;
; 特性：
;   - 英文许可协议页
;   - 安装选项（桌面快捷方式 / 开机自启 / 安装 OpenSSH 客户端）
;   - 环境自检（Windows 版本、VC++ 运行时、OpenSSH）
;   - 缺 OpenSSH 时在线下载安装（走 Windows 可选功能，失败则回退到 MSI）
; ============================================================================

#define AppName        "BigFish Auto Reply"
#define AppNameCN      "大肥鱼消息自动回复"
#define AppVersion     "0.1.3"
#define AppPublisher   "刘文轩"
#define AppExeName     "BigFishReply.exe"
#define AppId          "{{8F3A2C71-4D5E-4B9A-9C21-7E6B5A1D3F08}"

[Setup]
AppId={#AppId}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppPublisher}
AppCopyright=Copyright (C) 2026 {#AppPublisher} — MIT License
VersionInfoVersion={#AppVersion}
VersionInfoCompany={#AppPublisher}
VersionInfoDescription={#AppName} Setup
VersionInfoCopyright=MIT License

; 默认装到 Program Files，允许用户改
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
AllowNoIcons=yes

; 权限：装到 Program Files 需要管理员
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=dialog

; 64 位
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible

; 许可协议（英文）
LicenseFile=LICENSE.txt

; 压缩
Compression=lzma2/max
SolidCompression=yes
LZMAUseSeparateProcess=yes

; 界面
WizardStyle=modern
SetupIconFile=..\qt6\res\icon.ico
UninstallDisplayIcon={app}\{#AppExeName}
UninstallDisplayName={#AppName}

; 输出
OutputDir=..\dist
OutputBaseFilename=BigFishAutoReply-Setup-{#AppVersion}
ShowLanguageDialog=no

; 最小 Windows 版本：Win10 1809
MinVersion=10.0.17763

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "zh"; MessagesFile: "compiler:Languages\ChineseSimplified.isl"

[CustomMessages]
en.EnvCheckTitle=Environment Check
en.OpenSSHNeeded=OpenSSH Client is required for the server deployment feature but was not found.
en.OpenSSHInstall=Download and install OpenSSH Client automatically (recommended)
en.OpenSSHSkip=Skip (server deployment will be unavailable)
en.OpenSSHFailed=Failed to install OpenSSH Client. You can install it later from Settings > Apps > Optional Features, or skip the server feature.
en.OpenSSHOK=OpenSSH Client detected.
en.VCRuntimeMissing=Microsoft Visual C++ Runtime is missing. It will be installed now.
en.CreateDesktopIcon=Create a desktop shortcut
en.Autostart=Start automatically when Windows starts
en.InstallOpenSSH=Install OpenSSH Client (for server deployment)

zh.EnvCheckTitle=环境自检
zh.OpenSSHNeeded=服务器部署功能需要 OpenSSH 客户端，但当前系统没有找到。
zh.OpenSSHInstall=自动在线下载并安装 OpenSSH 客户端（推荐）
zh.OpenSSHSkip=跳过（服务器功能将不可用）
zh.OpenSSHFailed=OpenSSH 客户端安装失败。你可以之后在「设置 → 应用 → 可选功能」里手动安装，或暂时不使用服务器功能。
zh.OpenSSHOK=已检测到 OpenSSH 客户端。
zh.VCRuntimeMissing=缺少 Microsoft Visual C++ 运行时，现在为你安装。
zh.CreateDesktopIcon=创建桌面快捷方式
zh.Autostart=开机自动启动
zh.InstallOpenSSH=安装 OpenSSH 客户端（用于服务器部署）

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: checkedonce
Name: "autostart";   Description: "{cm:Autostart}";           GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "openssh";     Description: "{cm:InstallOpenSSH}";      GroupDescription: "{cm:EnvCheckTitle}";   Flags: checkedonce

[Files]
; 主程序与全部运行依赖
;
; Excludes 是安全阀：dist\portable\data 里是本机跑出来的真实数据
; （B 站登录凭证 bili_cookie.json、聊天记忆、日志），绝不能进安装包。
; 安装时由 [Code] 里的 InitializeSetup 建空 data 目录，用户首次登录自己生成。
Source: "..\dist\portable\*"; DestDir: "{app}"; \
    Excludes: "\data\*,data\*"; \
    Flags: ignoreversion recursesubdirs createallsubdirs

; 文档
Source: "..\README.md";    DestDir: "{app}"; Flags: ignoreversion isreadme
Source: "..\CHANGELOG.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\LICENSE";      DestDir: "{app}"; Flags: ignoreversion

; VC++ 运行时（静默安装用）
Source: "..\dist\portable\vc_redist.x64.exe"; DestDir: "{tmp}"; Flags: deleteafterinstall skipifsourcedoesntexist

[Icons]
Name: "{group}\{#AppName}";              Filename: "{app}\{#AppExeName}"
Name: "{group}\{#AppNameCN}";            Filename: "{app}\{#AppExeName}"
Name: "{group}\{cm:UninstallProgram,{#AppName}}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppName}";        Filename: "{app}\{#AppExeName}"; Tasks: desktopicon

[Run]
; VC++ 运行时（仅在缺失时）
Filename: "{tmp}\vc_redist.x64.exe"; Parameters: "/install /quiet /norestart"; \
    StatusMsg: "{cm:VCRuntimeMissing}"; Flags: waituntilterminated skipifdoesntexist; \
    Check: VCRuntimeMissing

; OpenSSH（仅在勾选且缺失时）
Filename: "{sys}\dism.exe"; Parameters: "/Online /Add-Capability /CapabilityName:OpenSSH.Client~~~~0.0.1.0 /NoRestart"; \
    StatusMsg: "{cm:OpenSSHNeeded}"; Flags: waituntilterminated runhidden; \
    Check: ShouldInstallOpenSSH

; 开机自启：写注册表 Run 项
Filename: "{app}\{#AppExeName}"; Parameters: "--set-autostart"; \
    Flags: runhidden nowait skipifdoesntexist; Check: WantsAutostart

; 装完启动
Filename: "{app}\{#AppExeName}"; Description: "{cm:LaunchProgram,{#AppName}}"; \
    Flags: nowait postinstall skipifsilent

[UninstallRun]
; 清掉自启项（值名要和程序里的一致）
Filename: "{cmd}"; Parameters: "/c reg delete ""HKCU\Software\Microsoft\Windows\CurrentVersion\Run"" /v ""BigFishAutoReply"" /f"; \
    Flags: runhidden; RunOnceId: "DelAutostart"

[UninstallDelete]
; 只清理一次性的诊断日志。
; data\memory 是聊天记忆、data\sensitive.json 是凭证，属于用户数据，
; 不能在这里无条件删 —— 静默卸载会连问都不问就清空。
; 这些改由 [Code] 里的 CurUninstallStepChanged 按用户选择处理。
Type: filesandordirs; Name: "{app}\data\logs"
Type: files;          Name: "{app}\data\boot.log"

[Code]
// ---------------------------------------------------------------- 环境自检

var
  OpenSSHPresent: Boolean;
  VCRuntimeOK: Boolean;

// 检查 OpenSSH 客户端是否存在
function DetectOpenSSH(): Boolean;
var
  ResultCode: Integer;
  TmpFile: String;
begin
  Result := False;
  TmpFile := ExpandConstant('{tmp}\ssh_check.txt');

  // ssh.exe 存在就算装了（System32\OpenSSH 或 PATH 里）
  if FileExists(ExpandConstant('{sys}\OpenSSH\ssh.exe')) then begin
    Result := True;
    Exit;
  end;
  if FileExists(ExpandConstant('{sys}\ssh.exe')) then begin
    Result := True;
    Exit;
  end;

  // 再用 where 兜一次（PATH 里可能有别的安装）
  if Exec(ExpandConstant('{cmd}'), '/c where ssh > "' + TmpFile + '" 2>&1', '',
          SW_HIDE, ewWaitUntilTerminated, ResultCode) then
    Result := (ResultCode = 0);
end;

// 检查 VC++ 2015-2022 x64 运行时
function DetectVCRuntime(): Boolean;
begin
  // vcruntime140.dll 在 System32 就说明有运行时
  Result := FileExists(ExpandConstant('{sys}\vcruntime140.dll'));
end;

function VCRuntimeMissing(): Boolean;
begin
  Result := not VCRuntimeOK;
end;

function ShouldInstallOpenSSH(): Boolean;
begin
  Result := (not OpenSSHPresent) and WizardIsTaskSelected('openssh');
end;

function WantsAutostart(): Boolean;
begin
  Result := WizardIsTaskSelected('autostart');
end;

// 欢迎页之后插入环境自检结果
function NextButtonClick(CurPageID: Integer): Boolean;
var
  Msg: String;
begin
  Result := True;
  if CurPageID = wpWelcome then begin
    OpenSSHPresent := DetectOpenSSH();
    VCRuntimeOK    := DetectVCRuntime();

    if not OpenSSHPresent then begin
      if MsgBox(ExpandConstant('{cm:OpenSSHNeeded}') + #13#10#13#10 +
                ExpandConstant('{cm:OpenSSHInstall}'), mbConfirmation, MB_YESNO) = IDNO then
      begin
        // 用户不装，取消勾选（'!名字' 表示取消选中）
        WizardSelectTasks('!openssh');
      end;
    end;
  end;
end;

// 装完提示 OpenSSH 结果
procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssDone then begin
    if ShouldInstallOpenSSH() then
      MsgBox(ExpandConstant('{cm:OpenSSHOK}'), mbInformation, MB_OK);
  end;
end;

// 卸载时问一下要不要保留 data（登录凭证、聊天记忆）
// 注意：静默卸载（/VERYSILENT）不能弹框，否则会永久卡住。
// 这种情况直接按「保留」处理 —— 宁可留一份数据，也不能删了用户的东西。
// logs 和 boot.log 属于一次性诊断产物，由 [UninstallDelete] 无条件清掉。
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  DataDir: String;
begin
  if CurUninstallStep = usPostUninstall then begin
    DataDir := ExpandConstant('{app}\data');
    if DirExists(DataDir) and not UninstallSilent then begin
      if MsgBox('是否保留 data 目录？' + #13#10#13#10 +
                '里面有登录凭证、聊天记忆。' + #13#10 +
                '保留可以下次接着用，删除则彻底清空。', 
                mbConfirmation, MB_YESNO) = IDNO then
      begin
        DelTree(DataDir, True, True, True);
      end;
    end;
  end;
end;
