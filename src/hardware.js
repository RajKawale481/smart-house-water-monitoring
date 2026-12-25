/**
 * Hardware adapter boundary. Implement this contract only after the project's
 * controller firmware protocol is confirmed. The default adapter deliberately
 * reports disconnected and never sends commands.
 */
export class HardwareAdapter {
  async getStatus() { return { connected:false, controllerId:null, firmwareVersion:null, lastCommunicationAt:null }; }
  async readTankLevels() { throw new Error('No hardware adapter configured'); }
  async readPumpStatus() { throw new Error('No hardware adapter configured'); }
  async commandPump(_command) { throw new Error('No hardware adapter configured'); }
}

export function validateHardwareCommand({status, sourceLitres, destinationLitres, destinationCapacity, command}) {
  if (!status?.connected) throw new Error('Command blocked: controller is offline.');
  if (command === 'start' && sourceLitres <= 0) throw new Error('Command blocked: source tank is empty.');
  if (command === 'start' && destinationLitres >= destinationCapacity) throw new Error('Command blocked: destination tank is full.');
  if (!['start','stop'].includes(command)) throw new Error('Unsupported pump command.');
  return true;
}
