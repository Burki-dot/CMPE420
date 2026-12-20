@echo off
cd /d "%~dp0"
echo === Python ===
python --version
echo === pyserial ===
python -m pip show pyserial >nul 2>&1 || python -m pip install -r ai_agent\requirements.txt
python -m pip show pyserial | findstr Version
echo === Agent on CNCB0 (Ctrl+C to stop) ===
python -u ai_agent\sentry_agent.py --port \\.\CNCB0
pause
