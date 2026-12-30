# ammonite-llm

Optional local LLM server for Ammonite: llama.cpp (b13019) with the Vulkan GPU
backend, serving an OpenAI-compatible API on port 8080.

    sudo apt install ammonite-llm
    sudo apt update && sudo apt install nvidia-driver-580   # NVIDIA cards only, then reboot
    sudo ammonite-llm-fetch-model
    curl http://localhost:8080/v1/models

- Binaries: /usr/lib/ammonite-llm/bin/llama-server and llama-cli
- Settings: /etc/default/ammonite-llm
- Models: /var/lib/ammonite-llm/models/
- Logs: journalctl -u ammonite-llm -b

The launcher uses the GPU with the most memory and pins the server to that
GPU's NUMA node. The service stays idle until a model is installed.
The API has no authentication and listens on all interfaces.
